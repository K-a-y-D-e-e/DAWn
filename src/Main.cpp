#include <JuceHeader.h>
#include "ChannelRackComponent.h"
#include "DAWLookAndFeel.h"
#include "PatternSerializer.h"
#include "PatternPlayback.h"

namespace te = tracktion;

namespace
{
    constexpr auto appName = "AI Driven DAW";

    //==============================================================================
    /** Owns the Tracktion objects. Use from the message thread only.

        The Engine owns the audio device manager (engine.getDeviceManager()) and
        opens the default devices when it is constructed. The Edit is in-memory
        (no project file) and owns the transport. `edit` is declared after
        `engine` so that it is destroyed first.
    */
    class EngineHost
    {
    public:
        EngineHost()
        {
            JUCE_ASSERT_MESSAGE_THREAD
            edit = te::Edit::createSingleTrackEdit (engine);
            jassert (edit != nullptr);
        }

        ~EngineHost()
        {
            JUCE_ASSERT_MESSAGE_THREAD
            stopTransport();
            edit.reset();
        }

        /** Null if the Edit could not be created. */
        te::Edit* getEdit() const                       { return edit.get(); }

        void startTransport()
        {
            JUCE_ASSERT_MESSAGE_THREAD

            if (edit != nullptr)
            {
                edit->getTransport().setPosition (te::TimePosition());
                edit->getTransport().play (false);
            }
        }

        void stopTransport()
        {
            JUCE_ASSERT_MESSAGE_THREAD

            if (edit != nullptr)
                edit->getTransport().stop (false, false);
        }

        double getTempoBpm() const
        {
            JUCE_ASSERT_MESSAGE_THREAD
            return edit != nullptr ? edit->tempoSequence.getTempo (0)->getBpm() : 120.0;
        }

        void setTempoBpm (double bpm)
        {
            JUCE_ASSERT_MESSAGE_THREAD

            if (edit != nullptr)
                edit->tempoSequence.getTempo (0)->setBpm (bpm);
        }

    private:
        te::Engine engine { appName };
        std::unique_ptr<te::Edit> edit;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EngineHost)
    };

    //==============================================================================
    class MainComponent  : public juce::Component,
                           private juce::Timer
    {
    public:
        MainComponent (EngineHost& host, DrumPattern& patternToEdit)
            : engineHost (host), pattern (patternToEdit), channelRack (patternToEdit)
        {
            if (auto* edit = host.getEdit())
                playback = std::make_unique<PatternPlayback> (*edit);

            channelRack.onLoadSample = [this] (int lane) { chooseSample (lane); };
            applyButton.onClick = [this] { applyPattern(); };
            playButton.onClick = [this] { engineHost.startTransport(); };
            stopButton.onClick = [this] { engineHost.stopTransport(); };

            addAndMakeVisible (applyButton);
            addAndMakeVisible (playButton);
            addAndMakeVisible (stopButton);

            titleLabel.setText ("AI DRIVEN DAW", juce::dontSendNotification);
            titleLabel.setFont (DAWTheme::Fonts::title());
            addAndMakeVisible (titleLabel);

            tempoLabel.setText ("BPM", juce::dontSendNotification);
            tempoLabel.setFont (DAWTheme::Fonts::heading());
            tempoLabel.setColour (juce::Label::textColourId, DAWTheme::Colours::textMuted);
            tempoLabel.setJustificationType (juce::Justification::centredRight);

            tempoSlider.setSliderStyle (juce::Slider::IncDecButtons);
            tempoSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 52, DAWTheme::Spacing::controlHeight);
            tempoSlider.setTitle ("Tempo (BPM)");
            tempoSlider.setRange (te::TempoSetting::minBPM, te::TempoSetting::maxBPM, 1.0);
            tempoSlider.setValue (host.getTempoBpm(), juce::dontSendNotification);
            tempoSlider.onValueChange = [this]
            {
                engineHost.setTempoBpm (tempoSlider.getValue());

                // Clips are placed in seconds, so they have to follow the new tempo.
                if (hasApplied)
                    applyPattern();
            };

            addAndMakeVisible (tempoLabel);
            addAndMakeVisible (tempoSlider);
            saveButton.onClick = [this] { choosePatternFileToSave(); };
            loadButton.onClick = [this] { choosePatternFileToLoad(); };

            addAndMakeVisible (saveButton);
            addAndMakeVisible (loadButton);
            statusLabel.setFont (DAWTheme::Fonts::body());
            addAndMakeVisible (statusLabel);
            showStatus (playback != nullptr ? "Ready" : "Tracktion Engine has no Edit.", playback == nullptr);
            addAndMakeVisible (channelRack);
            setSize (1100, 620);
            startTimerHz (15);   // only reflects the transport state in the UI
        }

        void paint (juce::Graphics& g) override
        {
            namespace C = DAWTheme::Colours;
            namespace S = DAWTheme::Spacing;

            g.fillAll (C::background);

            auto area = getLocalBounds();
            const auto toolbar = area.removeFromTop (S::toolbarHeight);
            const auto transportBar = area.removeFromTop (S::transportHeight);
            const auto statusBar = area.removeFromBottom (S::statusHeight);

            g.setColour (C::toolbar);
            g.fillRect (toolbar);
            g.fillRect (statusBar);
            g.setColour (C::panelHeader);
            g.fillRect (transportBar);

            g.setColour (C::border);

            for (const int y : { toolbar.getBottom() - 1, transportBar.getBottom() - 1, statusBar.getY() })
                g.drawHorizontalLine (y, 0.0f, static_cast<float> (getWidth()));

            for (const int x : separators)
                g.drawVerticalLine (x, static_cast<float> (transportBar.getY() + S::medium),
                                    static_cast<float> (transportBar.getBottom() - S::medium));

            g.setColour (C::textMuted);
            g.setFont (DAWTheme::Fonts::small());
            g.drawText (playback != nullptr ? "Tracktion Engine ready" : "Engine unavailable",
                        statusBar.withTrimmedRight (S::medium), juce::Justification::centredRight);
        }

        void resized() override
        {
            namespace S = DAWTheme::Spacing;

            auto area = getLocalBounds();

            // Toolbar: title on the left, pattern file actions on the right.
            auto toolbar = area.removeFromTop (S::toolbarHeight)
                               .reduced (S::medium, (S::toolbarHeight - S::controlHeight) / 2);
            titleLabel.setBounds (toolbar.removeFromLeft (160));
            saveButton.setBounds (toolbar.removeFromRight (100));
            toolbar.removeFromRight (S::small);
            loadButton.setBounds (toolbar.removeFromRight (100));

            // Transport bar: playback | tempo | pattern.
            auto transportBar = area.removeFromTop (S::transportHeight)
                                    .reduced (S::medium, (S::transportHeight - S::controlHeight) / 2);
            playButton.setBounds (transportBar.removeFromLeft (64));
            transportBar.removeFromLeft (1);
            stopButton.setBounds (transportBar.removeFromLeft (64));

            separators[0] = transportBar.getX() + S::large / 2;
            transportBar.removeFromLeft (S::large);
            tempoLabel.setBounds (transportBar.removeFromLeft (36));
            tempoSlider.setBounds (transportBar.removeFromLeft (116));

            separators[1] = transportBar.getX() + S::large / 2;
            transportBar.removeFromLeft (S::large);
            applyButton.setBounds (transportBar.removeFromLeft (160));

            statusLabel.setBounds (area.removeFromBottom (S::statusHeight)
                                       .withTrimmedLeft (S::small)
                                       .withTrimmedRight (160));

            area.reduce (S::medium, S::medium);
            channelRack.setBounds (area.removeFromTop (ChannelRackComponent::getPreferredHeight()));
        }

    private:
        void timerCallback() override
        {
            if (auto* edit = engineHost.getEdit())
                playButton.setToggleState (edit->getTransport().isPlaying(), juce::dontSendNotification);
        }

        void chooseSample (int lane)
        {
            openChooser ("Load " + juce::String (pattern.getLane (lane).name) + " Sample",
                         juce::FileBrowserComponent::openMode
                             | juce::FileBrowserComponent::canSelectFiles,
                         [this, lane] (const juce::File& file)
                         {
                             if (playback == nullptr)
                             {
                                 showStatus ("Tracktion Engine has no Edit.", true);
                                 return;
                             }

                             const auto result = playback->setSample (lane, file);

                             if (result.failed())
                             {
                                 showStatus (result.getErrorMessage(), true);
                                 return;
                             }

                             channelRack.setSample (lane, file);
                             showStatus ("Loaded " + file.getFileName() + ". Apply the pattern to hear it.", false);
                         },
                         "*.wav");
        }

        void applyPattern()
        {
            if (playback == nullptr)
            {
                showStatus ("Tracktion Engine has no Edit.", true);
                return;
            }

            const auto result = playback->apply (pattern);
            hasApplied = true;
            showStatus (result.message, result.isError);
        }

        void choosePatternFileToSave()
        {
            openChooser ("Save Pattern",
                         juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this] (juce::File file)
                         {
                             if (! file.hasFileExtension ("json"))
                             {
                                 file = file.withFileExtension ("json");

                                 // The dialog only asked about overwriting the name as typed.
                                 if (file.exists())
                                 {
                                     showStatus (file.getFileName() + " already exists. Choose it to overwrite.", true);
                                     return;
                                 }
                             }

                             const auto result = PatternSerializer::saveToFile (pattern, file);
                             showStatus (result.wasOk() ? "Saved " + file.getFileName()
                                                        : "Save failed: " + result.getErrorMessage(),
                                         result.failed());
                         });
        }

        void choosePatternFileToLoad()
        {
            openChooser ("Load Pattern",
                         juce::FileBrowserComponent::openMode
                             | juce::FileBrowserComponent::canSelectFiles,
                         [this] (const juce::File& file)
                         {
                             const auto result = PatternSerializer::loadFromFile (file, pattern);

                             if (result.wasOk())
                                 channelRack.refresh();

                             showStatus (result.wasOk() ? "Loaded " + file.getFileName()
                                                        : "Load failed: " + result.getErrorMessage(),
                                         result.failed());
                         });
        }

        void openChooser (const juce::String& title, int browserFlags,
                          std::function<void (juce::File)> onFileChosen,
                          const juce::String& filePattern = "*.json")
        {
            chooser = std::make_unique<juce::FileChooser> (
                title,
                juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                filePattern);

            // The chooser is a member, so destroying this component cancels the callback.
            chooser->launchAsync (browserFlags, [onFileChosen] (const juce::FileChooser& fc)
            {
                if (const auto file = fc.getResult(); file != juce::File())
                    onFileChosen (file);
            });
        }

        void showStatus (const juce::String& message, bool isError)
        {
            statusLabel.setColour (juce::Label::textColourId,
                                   isError ? DAWTheme::Colours::error : DAWTheme::Colours::text);
            statusLabel.setText (message, juce::dontSendNotification);
        }

        EngineHost& engineHost;
        DrumPattern& pattern;
        std::unique_ptr<PatternPlayback> playback;
        bool hasApplied = false;
        juce::TextButton applyButton { "Apply Pattern to Edit" }, playButton { "Play" }, stopButton { "Stop" };
        juce::TextButton saveButton { "Save Pattern" }, loadButton { "Load Pattern" };
        juce::Label statusLabel;
        std::unique_ptr<juce::FileChooser> chooser;

        std::array<int, 2> separators {};
        juce::TooltipWindow tooltips { this };   // shows full sample paths
        juce::Label titleLabel;
        juce::Label tempoLabel;
        juce::Slider tempoSlider;
        ChannelRackComponent channelRack;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
    };

    //==============================================================================
    class MainWindow  : public juce::DocumentWindow
    {
    public:
        MainWindow (EngineHost& host, DrumPattern& pattern)
            : DocumentWindow (appName, DAWTheme::Colours::background, DocumentWindow::allButtons)
        {
            setContentOwned (new MainComponent (host, pattern), true);
            setResizable (true, false);
            setResizeLimits (900, 420, 10000, 10000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
    };
}

//==============================================================================
class AIDrivenDAWApplication  : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override       { return appName; }
    const juce::String getApplicationVersion() override    { return ProjectInfo::versionString; }

    void initialise (const juce::String&) override
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        engineHost = std::make_unique<EngineHost>();
        mainWindow = std::make_unique<MainWindow> (*engineHost, drumPattern);
    }

    void shutdown() override
    {
        // UI first: later milestones will have components referring to the engine.
        mainWindow.reset();
        engineHost.reset();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

private:
    DAWLookAndFeel lookAndFeel;   // declared first, so it outlives the components
    DrumPattern drumPattern;
    std::unique_ptr<EngineHost> engineHost;
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (AIDrivenDAWApplication)
