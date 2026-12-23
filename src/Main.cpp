#include <JuceHeader.h>
#include "ChannelRackComponent.h"
#include "PatternSerializer.h"

namespace te = tracktion;

namespace
{
    constexpr auto appName = "AI Driven DAW";

    const juce::Colour backgroundColour { 0xff1b1d21 };
    const juce::Colour accentColour     { 0xffff8c1a };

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

        void startTransport()
        {
            JUCE_ASSERT_MESSAGE_THREAD

            if (edit != nullptr)
                edit->getTransport().play (false);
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
    class MainComponent  : public juce::Component
    {
    public:
        MainComponent (EngineHost& host, DrumPattern& patternToEdit)
            : pattern (patternToEdit), channelRack (patternToEdit)
        {
            tempoLabel.setText ("Tempo (BPM)", juce::dontSendNotification);
            tempoLabel.setJustificationType (juce::Justification::centredRight);

            tempoSlider.setSliderStyle (juce::Slider::IncDecButtons);
            tempoSlider.setRange (te::TempoSetting::minBPM, te::TempoSetting::maxBPM, 1.0);
            tempoSlider.setValue (host.getTempoBpm(), juce::dontSendNotification);
            tempoSlider.onValueChange = [this, &host] { host.setTempoBpm (tempoSlider.getValue()); };

            addAndMakeVisible (tempoLabel);
            addAndMakeVisible (tempoSlider);
            saveButton.onClick = [this] { choosePatternFileToSave(); };
            loadButton.onClick = [this] { choosePatternFileToLoad(); };

            addAndMakeVisible (saveButton);
            addAndMakeVisible (loadButton);
            addAndMakeVisible (statusLabel);
            addAndMakeVisible (channelRack);
            setSize (960, 600);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (backgroundColour);

            auto area = getLocalBounds().removeFromTop (headerHeight).withTrimmedTop (16);

            g.setColour (juce::Colours::white);
            g.setFont (juce::FontOptions (32.0f, juce::Font::bold));
            g.drawText (appName, area.removeFromTop (44), juce::Justification::centred);

            g.setColour (juce::Colours::lightgrey);
            g.setFont (juce::FontOptions (17.0f));
            g.drawText (juce::String::fromUTF8 ("Milestone 1 \xe2\x80\x94 Engine Shell"),
                        area.removeFromTop (26), juce::Justification::centred);

            g.setColour (accentColour);
            g.drawText ("Tracktion Engine ready",
                        area.removeFromTop (26), juce::Justification::centred);
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (16);
            area.removeFromTop (headerHeight - 16);

            auto tempoRow = area.removeFromTop (32);
            tempoLabel.setBounds (tempoRow.removeFromLeft (110));
            tempoSlider.setBounds (tempoRow.removeFromLeft (160));

            tempoRow.removeFromLeft (24);
            saveButton.setBounds (tempoRow.removeFromLeft (120));
            tempoRow.removeFromLeft (8);
            loadButton.setBounds (tempoRow.removeFromLeft (120));

            area.removeFromTop (4);
            statusLabel.setBounds (area.removeFromTop (24));
            area.removeFromTop (4);
            channelRack.setBounds (area.removeFromTop (juce::jmin (area.getHeight(), 240)));
        }

    private:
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
                          std::function<void (juce::File)> onFileChosen)
        {
            chooser = std::make_unique<juce::FileChooser> (
                title,
                juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                "*.json");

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
                                   isError ? juce::Colour (0xffff6b6b) : juce::Colours::lightgrey);
            statusLabel.setText (message, juce::dontSendNotification);
        }

        static constexpr int headerHeight = 130;

        DrumPattern& pattern;
        juce::TextButton saveButton { "Save Pattern" }, loadButton { "Load Pattern" };
        juce::Label statusLabel;
        std::unique_ptr<juce::FileChooser> chooser;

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
            : DocumentWindow (appName, backgroundColour, DocumentWindow::allButtons)
        {
            setContentOwned (new MainComponent (host, pattern), true);
            setResizable (true, false);
            setResizeLimits (720, 480, 10000, 10000);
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
        engineHost = std::make_unique<EngineHost>();
        mainWindow = std::make_unique<MainWindow> (*engineHost, drumPattern);
    }

    void shutdown() override
    {
        // UI first: later milestones will have components referring to the engine.
        mainWindow.reset();
        engineHost.reset();
    }

private:
    DrumPattern drumPattern;
    std::unique_ptr<EngineHost> engineHost;
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (AIDrivenDAWApplication)
