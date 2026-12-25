#include <JuceHeader.h>
#include "ChannelRackComponent.h"
#include "ExportOptionsComponent.h"
#include "PianoRollComponent.h"
#include "StepEditorComponent.h"
#include "StudioLookAndFeel.h"
#include "TransportControls.h"
#include "ProjectSerializer.h"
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

        te::Engine& getEngine()                         { return engine; }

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
        explicit MainComponent (EngineHost& host)
            : engineHost (host), channelRack (pattern, melody), stepEditor (pattern), pianoRoll (melody),
              exporter (host.getEngine())
        {
            if (auto* edit = host.getEdit())
                playback = std::make_unique<PatternPlayback> (*edit);

            channelRack.onLoadSample = [this] (int lane) { chooseSample (lane); };
            channelRack.onVolumeChange = [this] (int lane, double db) { if (playback) playback->setVolumeDb (lane, (float) db); };
            channelRack.onPanChange = [this] (int lane, double pan) { if (playback) playback->setPan (lane, (float) pan); };
            channelRack.onMuteChange = [this] (int lane, bool on) { if (playback) playback->setMuted (lane, on); };
            channelRack.onSoloChange = [this] (int lane, bool on) { if (playback) playback->setSoloed (lane, on); };

            channelRack.onLaneSelected = [this] (int lane) { stepEditor.setLane (lane); };
            channelRack.selectLane (0);

            stepEditor.getStepColumn = [this] (int step) { return channelRack.getStepColumn (step); };
            stepEditor.onChange = [this] { channelRack.refresh(); playbackIsStale = true; };
            pianoRoll.setBarLength (pattern.getLengthTicks());
            pianoRoll.onChange = [this] { channelRack.refresh(); playbackIsStale = true; };
            pianoRoll.onAudition = [this] (int note, int velocity) { if (playback) playback->audition (note, velocity); };
            pianoRoll.onAuditionEnd = [this] { if (playback) playback->stopAudition(); };
            channelRack.onPatternChange = [this] { playbackIsStale = true; };

            playButton.onClick = [this] { updatePlayback(); engineHost.startTransport(); };
            stopButton.onClick = [this] { engineHost.stopTransport(); };

            titleLabel.setText ("AI DRIVEN DAW", juce::dontSendNotification);
            titleLabel.setFont (Studio::Fonts::title());
            projectLabel.setText ("Untitled project", juce::dontSendNotification);
            projectLabel.setFont (Studio::Fonts::small());
            projectLabel.setColour (juce::Label::textColourId, Studio::Colours::textMuted);

            static_assert (juce::exactlyEqual (BeatProject::minTempoBpm, te::TempoSetting::minBPM)
                             && juce::exactlyEqual (BeatProject::maxTempoBpm, te::TempoSetting::maxBPM));
            tempo.setRange (BeatProject::minTempoBpm, BeatProject::maxTempoBpm, 1.0);
            tempo.setValue (host.getTempoBpm(), juce::dontSendNotification);
            tempo.onValueChange = [this]
            {
                engineHost.setTempoBpm (tempo.getValue());
                playbackIsStale = true;   // clips are placed in seconds
            };

            nudgeDown.setTitle ("Decrease tempo");
            nudgeDown.setTooltip ("Decrease tempo by 1 BPM");
            nudgeDown.onClick = [this] { tempo.setValue (tempo.getValue() - 1.0); };
            nudgeUp.setTitle ("Increase tempo");
            nudgeUp.setTooltip ("Increase tempo by 1 BPM");
            nudgeUp.onClick = [this] { tempo.setValue (tempo.getValue() + 1.0); };

            engineBadge.setReady (playback != nullptr);
            statusLabel.setFont (Studio::Fonts::body());

            for (auto* child : std::initializer_list<juce::Component*> {
                     &titleLabel, &projectLabel, &playButton, &stopButton, &nudgeDown, &tempo, &nudgeUp,
                     &engineBadge, &channelRack, &splitter, &stepEditor, &pianoRoll, &statusLabel,
                     &exportButton, &saveButton, &loadButton })   // last: they sit on the rack header
                addAndMakeVisible (child);

            splitter.setTitle ("Resize Channel Rack");

            showStatus (playback != nullptr ? "Ready" : "Tracktion Engine has no Edit.", playback == nullptr);

            // Workspace: Channel Rack, splitter, then the step editor and piano roll together.
            namespace M = Studio::Metrics;
            workspace.setItemLayout (0, ChannelRackComponent::getHeightForLaneHeight (M::laneMinHeight),
                                        ChannelRackComponent::getHeightForLaneHeight (M::laneMaxHeight),
                                        ChannelRackComponent::getHeightForLaneHeight (44));
            workspace.setItemLayout (1, M::splitterHeight, M::splitterHeight, M::splitterHeight);
            workspace.setItemLayout (2, StepEditorComponent::preferredHeight + 150, -1.0, -1.0);

            saveButton.onClick = [this] { chooseProjectFileToSave(); };
            loadButton.onClick = [this] { chooseProjectFileToOpen(); };
            exportButton.onClick = [this] { exportButtonClicked(); };

            setSize (1200, 800);
            startTimerHz (30);   // reflects the transport in the UI; schedules no audio
        }

        void paint (juce::Graphics& g) override
        {
            namespace C = Studio::Colours;
            namespace M = Studio::Metrics;

            g.fillAll (C::canvas);

            auto area = getLocalBounds();
            auto header = area.removeFromTop (M::headerHeight);
            auto status = area.removeFromBottom (M::statusHeight);

            g.setColour (C::panel);
            g.fillRect (header);
            g.fillRect (status);
            g.setColour (C::bevel);
            g.fillRect (header.withHeight (1));
            g.setColour (C::divider);
            g.fillRect (header.removeFromBottom (2));
            g.fillRect (status.removeFromTop (1));

            for (const int x : separators)
                g.fillRect (x, header.getY() + M::padding, 1, header.getHeight() - 2 * M::padding);
        }

        void resized() override
        {
            namespace M = Studio::Metrics;

            auto area = getLocalBounds();

            // Transport header: identity | play, stop | tempo ... engine badge.
            auto header = area.removeFromTop (M::headerHeight).reduced (M::sectionGap, M::padding);
            auto identity = header.removeFromLeft (150);
            titleLabel.setBounds (identity.removeFromTop (20));
            projectLabel.setBounds (identity);

            auto nextSection = [&header] (int& separator)
            {
                separator = header.getX() + M::sectionGap;
                header.removeFromLeft (2 * M::sectionGap);
            };

            const auto centred = [&header] (int width, int height = M::controlHeight)
            {
                return header.removeFromLeft (width).withSizeKeepingCentre (width, height);
            };

            nextSection (separators[0]);
            playButton.setBounds (centred (M::iconButtonWidth));
            header.removeFromLeft (2);
            stopButton.setBounds (centred (M::iconButtonWidth));

            nextSection (separators[1]);
            nudgeDown.setBounds (centred (24));
            header.removeFromLeft (M::gap);
            tempo.setBounds (centred (112, 36));
            header.removeFromLeft (M::gap);
            nudgeUp.setBounds (centred (24));

            engineBadge.setBounds (header.removeFromRight (132).withSizeKeepingCentre (132, 24));

            statusLabel.setBounds (area.removeFromBottom (M::statusHeight).reduced (M::padding, 0));

            juce::Component* items[] { &channelRack, &splitter, nullptr };
            workspace.layOutComponents (items, 3, area.getX(), area.getY(), area.getWidth(), area.getHeight(),
                                        true, true);

            area.setTop (splitter.getBottom());
            stepEditor.setBounds (area.removeFromTop (StepEditorComponent::preferredHeight));   // follows the pad columns
            pianoRoll.setBounds (area);

            // Pattern actions live in the Channel Rack header.
            auto actions = channelRack.getBounds().removeFromTop (M::panelHeaderHeight).reduced (M::gap, 3);
            saveButton.setBounds (actions.removeFromRight (96));
            actions.removeFromRight (M::gap);
            loadButton.setBounds (actions.removeFromRight (96));
            actions.removeFromRight (M::sectionGap);
            exportButton.setBounds (actions.removeFromRight (110));
        }

    private:
        void timerCallback() override
        {
            if (exporter.isRunning())
                exportButton.setButtonText ("Cancel (" + juce::String (juce::roundToInt (exporter.getProgress() * 100.0f)) + "%)");

            auto* edit = engineHost.getEdit();

            if (edit == nullptr || playback == nullptr)
                return;

            if (playbackIsStale)
                updatePlayback();

            const bool isPlaying = edit->getTransport().isPlaying();
            playButton.setToggleState (isPlaying, juce::dontSendNotification);

            for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
                channelRack.setPlayheadStep (lane, isPlaying ? playback->getPlayingStep (pattern, lane) : -1);

            pianoRoll.setPlayheadTick (isPlaying ? playback->getPlayingTick (pattern, melody) : -1);
        }

        void chooseSample (int lane)
        {
            openChooser ("Load " + juce::String (BeatProject::getChannelName (pattern, lane)) + " Sample",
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
                             showStatus ("Loaded " + file.getFileName(), false);
                             playbackIsStale = true;
                         },
                         "*.wav");
        }

        /** Makes playback match the pattern, samples and tempo now. */
        void updatePlayback()
        {
            playbackIsStale = false;

            if (playback == nullptr)
                return;

            const auto result = playback->update (pattern, melody);

            // Reported once, not again for every edit that leaves it unresolved.
            if (result.message != lastPlaybackMessage)
            {
                const bool isShowingLast = statusLabel.getText() == lastPlaybackMessage;
                lastPlaybackMessage = result.message;

                if (result.message.isNotEmpty())
                    showStatus (result.message, result.isError);
                else if (isShowingLast)
                    showStatus ("Ready", false);
            }
        }

        void chooseProjectFileToSave()
        {
            openChooser ("Save Beat",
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

                             const auto result = ProjectSerializer::saveToFile (getProject(), file);

                             if (result.wasOk())
                                 showProjectName (file);

                             showStatus (result.wasOk() ? "Saved " + file.getFileName()
                                                        : "Save failed: " + result.getErrorMessage(),
                                         result.failed());
                         });
        }

        void chooseProjectFileToOpen()
        {
            openChooser ("Open Beat",
                         juce::FileBrowserComponent::openMode
                             | juce::FileBrowserComponent::canSelectFiles,
                         [this] (const juce::File& file)
                         {
                             auto project = getProject();   // what an older, pattern-only file leaves unchanged
                             const auto result = ProjectSerializer::loadFromFile (file, project);

                             if (result.failed())
                             {
                                 showStatus ("Open failed: " + result.getErrorMessage(), true);
                                 return;
                             }

                             const auto missing = setProject (project);
                             showProjectName (file);

                             showStatus (missing.isEmpty() ? "Opened " + file.getFileName()
                                                           : "Opened " + file.getFileName() + ". Missing samples: "
                                                                 + missing.joinIntoString (", "),
                                         ! missing.isEmpty());
                         });
        }

        BeatProject getProject() const
        {
            BeatProject project;
            project.tempoBpm = tempo.getValue();
            project.pattern = pattern;
            project.melody = melody;

            for (int lane = 0; lane < BeatProject::numChannels; ++lane)
                project.channels[static_cast<size_t> (lane)] = channelRack.getSettings (lane);

            return project;
        }

        /** Returns the names of the samples that could not be read. */
        juce::StringArray setProject (const BeatProject& project)
        {
            juce::StringArray missing;

            pattern = project.pattern;
            melody = project.melody;
            channelRack.refresh();
            stepEditor.refresh();
            pianoRoll.setBarLength (pattern.getLengthTicks());
            pianoRoll.refresh();
            tempo.setValue (project.tempoBpm);

            for (int lane = 0; lane < BeatProject::numChannels; ++lane)
            {
                const auto& channel = project.channels[static_cast<size_t> (lane)];
                const bool isReadable = playback != nullptr ? playback->restoreSample (lane, channel.sample)
                                                            : channel.sample == juce::File() || channel.sample.existsAsFile();

                channelRack.setMixer (lane, channel);
                channelRack.setSample (lane, channel.sample, ! isReadable);

                if (! isReadable)
                    missing.add (channel.sample.getFileName());
            }

            playbackIsStale = true;
            return missing;
        }

        void exportButtonClicked()
        {
            if (exporter.isRunning())
            {
                exporter.cancel();
                exportButton.setButtonText (exportText);
                showStatus ("Export cancelled", false);
                return;
            }

            auto content = std::make_unique<ExportOptionsComponent> (exportOptions, [this] (const ExportOptions& options)
            {
                exportOptions = options;
                chooseExportFile();
            });

            juce::CallOutBox::launchAsynchronously (std::move (content), getLocalArea (&exportButton, exportButton.getLocalBounds()), this);
        }

        void chooseExportFile()
        {
            openChooser ("Export WAV",
                         juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this] (juce::File file)
                         {
                             const auto typed = file;

                             if (! file.hasFileExtension ("wav"))
                                 file = file.getSiblingFile (file.getFileName() + ".wav");

                             // The dialog only asked about overwriting the name as typed.
                             juce::StringArray existing;

                             if (file != typed && file.exists())
                                 existing.add (file.getFileName());

                             if (exportOptions.includeStems)
                                 for (const auto& stem : BeatExporter::getStemFiles (getProject(), file))
                                     if (stem.exists())
                                         existing.add (stem.getFileName());

                             if (existing.isEmpty())
                             {
                                 startExport (file);
                                 return;
                             }

                             overwriteQuestion = juce::AlertWindow::showScopedAsync (
                                 juce::MessageBoxOptions()
                                     .withIconType (juce::MessageBoxIconType::WarningIcon)
                                     .withTitle ("Replace files?")
                                     .withMessage ("These files already exist:\n" + existing.joinIntoString ("\n"))
                                     .withButton ("Replace", 1)
                                     .withButton (juce::MessageBoxButtonOptions ("Cancel", 0).withRole (juce::MessageBoxButtonRole::cancel))
                                     .withAssociatedComponent (this),
                                 [this, file] (int button) { if (button == 1) startExport (file); });
                         },
                         "*.wav");
        }

        void startExport (const juce::File& file)
        {
            const auto result = exporter.start (getProject(), file, exportOptions,
                                                [this] (const BeatExporter::Outcome& outcome) { exportFinished (outcome); });

            if (result.failed())
                showStatus ("Export failed: " + result.getErrorMessage(), true);
            else
                showStatus ("Exporting " + file.getFileName(), false);
        }

        void exportFinished (const BeatExporter::Outcome& outcome)
        {
            exportButton.setButtonText (exportText);

            if (outcome.result.failed())
            {
                showStatus ("Export failed: " + outcome.result.getErrorMessage(), true);
                return;
            }

            auto message = "Exported " + outcome.files.getFirst().getFileName();

            if (outcome.files.size() > 1)
                message << " and " << outcome.files.size() - 1 << " stem(s)";

            juce::StringArray clipped;

            for (const auto& file : outcome.clipped)
                clipped.add (file.getFileName());

            if (! clipped.isEmpty())
                message << ". Too loud, so it distorts: " << clipped.joinIntoString (", ") << ". Lower the channel volumes.";

            showStatus (message, ! clipped.isEmpty());
        }

        void showProjectName (const juce::File& file)
        {
            projectLabel.setText (file.getFileNameWithoutExtension(), juce::dontSendNotification);
            projectLabel.setTooltip (file.getFullPathName());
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
                                   isError ? Studio::Colours::error : Studio::Colours::textMuted);
            statusLabel.setText (message, juce::dontSendNotification);
        }

        EngineHost& engineHost;
        DrumPattern pattern;
        Melody melody;
        std::unique_ptr<PatternPlayback> playback;
        bool playbackIsStale = true;        // the timer updates it, which limits the rate while dragging
        juce::String lastPlaybackMessage;
        static constexpr auto exportText = "Export WAV...";
        juce::TextButton exportButton { exportText };
        juce::TextButton saveButton { "Save Beat" }, loadButton { "Open Beat" };
        juce::TextButton nudgeDown { "-" }, nudgeUp { "+" };
        IconButton playButton { "Play", Studio::Icon::play }, stopButton { "Stop", Studio::Icon::stop };
        BpmReadout tempo;
        EngineStatusBadge engineBadge;
        juce::Label statusLabel;
        std::unique_ptr<juce::FileChooser> chooser;

        std::array<int, 2> separators {};
        juce::TooltipWindow tooltips { this };
        juce::Label titleLabel, projectLabel;
        ChannelRackComponent channelRack;
        StepEditorComponent stepEditor;
        PianoRollComponent pianoRoll;

        BeatExporter exporter;
        ExportOptions exportOptions;
        juce::ScopedMessageBox overwriteQuestion;
        juce::StretchableLayoutManager workspace;
        juce::StretchableLayoutResizerBar splitter { &workspace, 1, false };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
    };

    //==============================================================================
    class MainWindow  : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (EngineHost& host)
            : DocumentWindow (appName, Studio::Colours::canvas, DocumentWindow::allButtons)
        {
            setContentOwned (new MainComponent (host), true);
            setResizable (true, false);
            setResizeLimits (960, 640, 10000, 10000);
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
        mainWindow = std::make_unique<MainWindow> (*engineHost);
    }

    void shutdown() override
    {
        // UI first: later milestones will have components referring to the engine.
        mainWindow.reset();
        engineHost.reset();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

private:
    StudioLookAndFeel lookAndFeel;   // declared first, so it outlives the components
    std::unique_ptr<EngineHost> engineHost;
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (AIDrivenDAWApplication)
