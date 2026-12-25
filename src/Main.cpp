#include <JuceHeader.h>
#include "ChannelRackComponent.h"
#include "CoProducerPanel.h"
#include "ExportOptionsComponent.h"
#include "MixerComponent.h"
#include "PianoRollComponent.h"
#include "PlaylistComponent.h"
#include "PluginPanel.h"
#include "PluginWindows.h"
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

        void startTransport (int tick)
        {
            JUCE_ASSERT_MESSAGE_THREAD

            if (edit != nullptr)
            {
                edit->getTransport().setPosition (edit->tempoSequence.toTime (te::BeatPosition::fromBeats (
                    static_cast<double> (tick) / PatternPlayback::ticksPerQuarterNote)));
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
        te::Engine engine { appName, std::make_unique<StudioUIBehaviour>(), std::make_unique<StudioEngineBehaviour>() };
        std::unique_ptr<te::Edit> edit;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EngineHost)
    };

    //==============================================================================
    class MainComponent  : public juce::Component,
                           private juce::Timer
    {
    public:
        explicit MainComponent (EngineHost& host)
            : engineHost (host), channelRack (getPattern()), stepEditor (getPattern().drums), pianoRoll (getPattern()),
              playlist (project), exporter (host.getEngine())
        {
            if (auto* edit = host.getEdit())
            {
                playback = std::make_unique<PatternPlayback> (*edit);
                plugins = std::make_unique<PluginRack> (*edit, *playback);
                pluginPanel = std::make_unique<PluginPanel> (host.getEngine(), *plugins);
                pluginPanel->onError = [this] (const juce::String& message) { showStatus (message, true); };
                pluginPanel->onInstrumentChange = [this]
                {
                    for (int channel = BeatProject::melodyChannel; channel < BeatProject::numChannels; ++channel)
                    {
                        const auto& instrument = plugins->getInstrument (channel);
                        channelRack.setInstrumentPlugin (channel, instrument && instrument->plugin != nullptr ? instrument->saved.description.name
                                                                                                             : juce::String());
                    }

                    playbackIsStale = true;    // the grand piano may be needed now
                };
                pluginPanel->onManagePlugins = [this] (bool shouldScan) { showPluginManager (engineHost.getEngine(), pluginManagerWindow, shouldScan); };
                mixer.addAndMakeVisible (*pluginPanel);
                mixer.onChannelSelected = [this] (int channel) { pluginPanel->setChannel (channel); };
            }

            channelRack.onLoadSample = [this] (int lane) { chooseSample (lane); };
            channelRack.onChannelChange = [this] (int channel, const MixerControls& controls) { mixerChanged (channel, controls); };
            mixer.onChannelChange = [this] (int channel, const MixerControls& controls) { mixerChanged (channel, controls); };
            mixer.onMasterVolumeChange = [this] (double db)
            {
                project.masterVolumeDb = db;
                applyMasterVolume();
            };
            applyMasterVolume();

            channelRack.onLaneSelected = [this] (int lane) { stepEditor.setLane (lane); };
            channelRack.selectLane (0);

            stepEditor.getStepColumn = [this] (int step) { return channelRack.getStepColumn (step); };
            stepEditor.onChange = [this] { channelRack.refresh(); playbackIsStale = true; };
            pianoRoll.onChange = [this] { channelRack.refresh(); playlist.refresh(); playbackIsStale = true; };
            pianoRoll.onAudition = [this] (int note, int velocity) { if (playback) playback->audition (pianoRoll.getChannel(), note, velocity); };
            pianoRoll.onAuditionEnd = [this] { if (playback) playback->stopAudition(); };
            pianoRoll.onChannelChange = [this] { if (playback) playback->prepareInstrument (pianoRoll.getChannel()); };
            channelRack.onNotesClicked = [this] (int channel) { pianoRoll.setChannel (channel); showView (View::pianoRoll); };
            channelRack.onPatternChange = [this] { playlist.refresh(); playbackIsStale = true; };

            playlist.onChange = [this]
            {
                if (! isPlaying())
                    setSongMode (true);   // so that Play plays what was just edited

                playbackIsStale = true;
            };
            playlist.onOpenPattern = [this] (int index) { showPattern (index); showView (View::pianoRoll); };
            playlist.onStartBarChange = [this] { setSongMode (true); if (isPlaying()) play(); };

            coProducer.onPreview = [this] (const GeneratedBeat& beat) { startPreview (beat); };
            coProducer.onStopPreview = [this] { engineHost.stopTransport(); endPreview(); };
            coProducer.onReplace = [this] (const GeneratedBeat& beat) { replaceBeatClicked (beat); };
            coProducer.onAdd = [this] (const GeneratedBeat& beat) { addGeneratedBeat (beat); };

            playButton.onClick = [this] { play(); };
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

            const auto setUpChoice = [] (juce::TextButton& button, int group, const juce::String& tooltip, std::function<void()> onClick)
            {
                button.setClickingTogglesState (true);
                button.setRadioGroupId (group);
                button.setTooltip (tooltip);
                button.onClick = [&button, onClick = std::move (onClick)] { if (button.getToggleState()) onClick(); };
            };

            setUpChoice (patternModeButton, 1, "Play loops the selected pattern", [this] { setSongMode (false); });
            setUpChoice (songModeButton, 1, "Play plays the playlist", [this] { setSongMode (true); });
            patternModeButton.setToggleState (true, juce::dontSendNotification);

            setUpChoice (pianoRollButton, 2, "Edit the steps and notes of the selected pattern", [this] { showView (View::pianoRoll); });
            setUpChoice (playlistButton, 2, "Arrange patterns into a song", [this] { showView (View::playlist); });
            setUpChoice (mixerButton, 2, "Volumes, panning and levels", [this] { showView (View::mixer); });
            setUpChoice (coProducerButton, 2, "Describe a beat, and get patterns that you can edit", [this] { showView (View::coProducer); });

            patternSelector.setEditableText (true);
            patternSelector.setTitle ("Pattern");
            patternSelector.setTooltip ("The pattern being edited. Type to rename it.");
            patternSelector.onChange = [this] { patternSelectorChanged(); };
            addPatternButton.setTooltip ("Add an empty pattern");
            addPatternButton.setTitle ("Add pattern");
            addPatternButton.onClick = [this] { addPattern ({}); };
            copyPatternButton.setTooltip ("Add a copy of this pattern");
            copyPatternButton.onClick = [this] { addPattern (getPattern()); };
            deletePatternButton.setTooltip ("Delete this pattern, and remove it from the playlist");
            deletePatternButton.onClick = [this] { deletePatternClicked(); };

            engineBadge.setReady (playback != nullptr);
            statusLabel.setFont (Studio::Fonts::body());

            for (auto* child : std::initializer_list<juce::Component*> {
                     &titleLabel, &projectLabel, &playButton, &stopButton, &nudgeDown, &tempo, &nudgeUp,
                     &patternModeButton, &songModeButton, &pianoRollButton, &playlistButton, &mixerButton, &coProducerButton,
                     &engineBadge, &channelRack, &splitter, &stepEditor, &pianoRoll, &statusLabel,
                     &patternSelector, &addPatternButton, &copyPatternButton, &deletePatternButton,
                     &exportButton, &saveButton, &loadButton })   // last: they sit on the rack header
                addAndMakeVisible (child);

            addChildComponent (playlist);
            addChildComponent (mixer);
            addChildComponent (coProducer);
            showView (View::pianoRoll);
            showPattern (0);

            splitter.setTitle ("Resize Channel Rack");

            showStatus (playback != nullptr ? "Ready" : "Tracktion Engine has no Edit.", playback == nullptr);

            // Workspace: Channel Rack, splitter, then the step editor and piano roll, the playlist, the mixer or the co-producer.
            namespace M = Studio::Metrics;
            workspace.setItemLayout (0, ChannelRackComponent::getHeightForLaneHeight (M::laneMinHeight),
                                        ChannelRackComponent::getHeightForLaneHeight (M::laneMaxHeight),
                                        ChannelRackComponent::getHeightForLaneHeight (38));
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

            nextSection (separators[2]);
            patternModeButton.setBounds (centred (54));
            header.removeFromLeft (2);
            songModeButton.setBounds (centred (54));

            nextSection (separators[3]);
            pianoRollButton.setBounds (centred (80));
            header.removeFromLeft (2);
            playlistButton.setBounds (centred (80));
            header.removeFromLeft (2);
            mixerButton.setBounds (centred (80));
            header.removeFromLeft (2);
            coProducerButton.setBounds (centred (96));

            // Only the light of the badge fits in a narrow window.
            const int badgeWidth = getWidth() >= 1100 ? 132 : 28;
            engineBadge.setBounds (header.removeFromRight (badgeWidth).withSizeKeepingCentre (badgeWidth, 24));

            statusLabel.setBounds (area.removeFromBottom (M::statusHeight).reduced (M::padding, 0));

            juce::Component* items[] { &channelRack, &splitter, nullptr };
            workspace.layOutComponents (items, 3, area.getX(), area.getY(), area.getWidth(), area.getHeight(),
                                        true, true);

            area.setTop (splitter.getBottom());
            playlist.setBounds (area);
            mixer.setBounds (area);
            coProducer.setBounds (area);

            if (pluginPanel != nullptr)
                pluginPanel->setBounds (mixer.getSpareBounds().withWidth (juce::jmin (360, mixer.getSpareBounds().getWidth())));

            stepEditor.setBounds (area.removeFromTop (StepEditorComponent::preferredHeight));   // follows the pad columns
            pianoRoll.setBounds (area);

            // Pattern and file actions live in the Channel Rack header.
            auto actions = channelRack.getBounds().removeFromTop (M::panelHeaderHeight).reduced (M::gap, 3);
            auto patternActions = actions.withTrimmedLeft (116);
            patternSelector.setBounds (patternActions.removeFromLeft (180));

            for (auto* button : { &addPatternButton, &copyPatternButton, &deletePatternButton })
            {
                patternActions.removeFromLeft (M::gap);
                button->setBounds (patternActions.removeFromLeft (button == &addPatternButton ? 26 : 56));
            }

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

            // Any edit means that the user is back at their own beat.
            if (preview && (playbackIsStale || ! isPlaying()))
            {
                engineHost.stopTransport();
                endPreview();
            }

            if (playbackIsStale)
                updatePlayback();

            playButton.setToggleState (isPlaying(), juce::dontSendNotification);

            const int tick = isPlaying() && ! preview ? playback->getPlayingTick (sequenceLength) : -1;
            const int patternTick = songMode ? getTickInPattern (tick) : tick;
            const auto& pattern = getPattern();

            for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
                channelRack.setPlayheadStep (lane, patternTick < 0 ? -1 : getStepAtTick (pattern.drums, lane, patternTick % pattern.drums.getLengthTicks()));

            pianoRoll.setPlayheadTick (patternTick);
            playlist.setPlayheadTick (songMode ? tick : -1);

            for (int channel = 0; channel < BeatProject::numChannels; ++channel)
                mixer.setChannelLevel (channel, playback->getChannelLevel (channel));

            mixer.setMasterLevel (playback->getMasterLevel());
        }

        //==============================================================================
        enum class View { pianoRoll, playlist, mixer, coProducer };

        BeatPattern& getPattern()                 { return project.patterns[static_cast<size_t> (currentPattern)]; }

        bool isPlaying() const
        {
            auto* edit = engineHost.getEdit();
            return edit != nullptr && edit->getTransport().isPlaying();
        }

        /** Where the selected pattern is while the song is at a tick, or -1 if it is not playing then. */
        int getTickInPattern (int songTick) const
        {
            if (songTick >= 0)
            {
                const int length = project.patterns[static_cast<size_t> (currentPattern)].getLengthTicks();

                for (const auto& clip : project.playlist)
                    if (const int tick = songTick - clip.startBar * PlaylistClip::ticksPerBar;
                        clip.pattern == currentPattern && tick >= 0 && tick < length)
                        return tick;
            }

            return -1;
        }

        void play()
        {
            endPreview();
            updatePlayback();
            const int start = playlist.getStartBar() * PlaylistClip::ticksPerBar;
            engineHost.startTransport (songMode && start < sequenceLength ? start : 0);
        }

        /** Chooses whether Play loops the selected pattern or plays the playlist. */
        void setSongMode (bool shouldPlaySong)
        {
            if (songMode == shouldPlaySong)
                return;

            songMode = shouldPlaySong;
            (songMode ? songModeButton : patternModeButton).setToggleState (true, juce::dontSendNotification);
            exportOptions.wholeSong = songMode;
            playbackIsStale = true;

            if (isPlaying())
                play();   // the old position means nothing on the new timeline
        }

        /** Plays a generated beat with the project's sounds, without changing the project. */
        void startPreview (const GeneratedBeat& beat)
        {
            if (playback == nullptr)
                return;

            preview = beat;
            engineHost.setTempoBpm (beat.tempoBpm);
            updatePlayback();
            engineHost.startTransport (0);
            coProducer.setPreviewing (true);
        }

        /** Goes back to the project. The caller stops the transport if it should. */
        void endPreview()
        {
            if (! preview)
                return;

            preview.reset();
            engineHost.setTempoBpm (tempo.getValue());
            coProducer.setPreviewing (false);
            playbackIsStale = true;
        }

        void replaceBeatClicked (const GeneratedBeat& beat)
        {
            const bool isEmpty = std::all_of (project.patterns.begin(), project.patterns.end(), [] (const auto& p) { return p.isEmpty(); });

            if (isEmpty)
            {
                replaceWithGeneratedBeat (beat);
                return;
            }

            question = juce::AlertWindow::showScopedAsync (
                juce::MessageBoxOptions()
                    .withIconType (juce::MessageBoxIconType::WarningIcon)
                    .withTitle ("Replace your beat?")
                    .withMessage ("This replaces all patterns, the playlist and the tempo. Your samples, plugins and mixer settings stay. It cannot be undone.")
                    .withButton ("Replace", 1)
                    .withButton (juce::MessageBoxButtonOptions ("Cancel", 0).withRole (juce::MessageBoxButtonRole::cancel))
                    .withAssociatedComponent (this),
                [this, beat] (int button) { if (button == 1) replaceWithGeneratedBeat (beat); });
        }

        void replaceWithGeneratedBeat (const GeneratedBeat& beat)
        {
            auto changed = getProject();
            beat.replaceIn (changed);
            useGeneratedBeat (changed, 0, ! beat.playlist.empty());
            showStatus ("Your project now has " + beat.name + ". Every step and note can be edited.", false);
        }

        void addGeneratedBeat (const GeneratedBeat& beat)
        {
            auto changed = getProject();
            const int firstNewPattern = static_cast<int> (changed.patterns.size());

            if (const auto result = beat.addTo (changed); result.failed())
            {
                showStatus (result.getErrorMessage(), true);
                return;
            }

            useGeneratedBeat (changed, firstNewPattern, ! beat.playlist.empty());

            if (beat.playlist.empty())
                showStatus ("Added the pattern " + beat.name + ". Place it in the playlist to use it in your song.", false);
            else
                showStatus ("Added the patterns of " + beat.name + ", and placed them after your song. Your tempo stays at "
                              + tempo.getTextFromValue (tempo.getValue()) + " BPM.", false);
        }

        /** Only the patterns, playlist and tempo have changed, so the plugins are left alone. */
        void useGeneratedBeat (BeatProject& changed, int patternToShow, bool hasArrangement)
        {
            if (isPlaying())
                engineHost.stopTransport();

            endPreview();
            project.patterns = std::move (changed.patterns);
            project.playlist = std::move (changed.playlist);
            tempo.setValue (changed.tempoBpm, juce::sendNotificationSync);
            showPattern (patternToShow);
            setSongMode (hasArrangement);

            if (hasArrangement)
                showView (View::playlist);
        }

        void showView (View view)
        {
            auto& button = view == View::pianoRoll ? pianoRollButton : view == View::playlist ? playlistButton
                         : view == View::mixer ? mixerButton : coProducerButton;
            button.setToggleState (true, juce::dontSendNotification);
            stepEditor.setVisible (view == View::pianoRoll);
            pianoRoll.setVisible (view == View::pianoRoll);
            playlist.setVisible (view == View::playlist);
            mixer.setVisible (view == View::mixer);
            coProducer.setVisible (view == View::coProducer);
        }

        /** Selects the pattern to edit. Call it after every change to the list of patterns,
            because the editors refer to a pattern in it.
        */
        void showPattern (int index)
        {
            currentPattern = index;
            channelRack.setPattern (getPattern());
            stepEditor.setPattern (getPattern().drums);
            pianoRoll.setPattern (getPattern());
            playlist.setCurrentPattern (index);
            playlist.refresh();

            patternSelector.clear (juce::dontSendNotification);

            for (int i = 0; i < static_cast<int> (project.patterns.size()); ++i)
                patternSelector.addItem (project.patterns[static_cast<size_t> (i)].name, i + 1);

            patternSelector.setSelectedId (index + 1, juce::dontSendNotification);
            addPatternButton.setEnabled (project.patterns.size() < BeatProject::maxPatterns);
            copyPatternButton.setEnabled (addPatternButton.isEnabled());
            deletePatternButton.setEnabled (project.patterns.size() > 1);
            playbackIsStale = true;
        }

        void patternSelectorChanged()
        {
            const int index = patternSelector.getSelectedItemIndex();
            const auto name = patternSelector.getText().trim();

            if (index >= 0)
            {
                showPattern (index);
                return;
            }

            // Text that is not in the list is a new name.
            if (name.isNotEmpty())
                getPattern().name = name;

            showPattern (currentPattern);
        }

        void addPattern (BeatPattern pattern)
        {
            // The next name that is free.
            for (size_t number = project.patterns.size() + 1;; ++number)
            {
                pattern.name = "Pattern " + juce::String (number);

                if (std::none_of (project.patterns.begin(), project.patterns.end(), [&pattern] (const auto& p) { return p.name == pattern.name; }))
                    break;
            }

            project.patterns.push_back (std::move (pattern));
            showPattern (static_cast<int> (project.patterns.size()) - 1);
        }

        void deletePatternClicked()
        {
            question = juce::AlertWindow::showScopedAsync (
                juce::MessageBoxOptions()
                    .withIconType (juce::MessageBoxIconType::WarningIcon)
                    .withTitle ("Delete pattern?")
                    .withMessage ("This deletes " + getPattern().name + " and removes it from the playlist. It cannot be undone.")
                    .withButton ("Delete", 1)
                    .withButton (juce::MessageBoxButtonOptions ("Cancel", 0).withRole (juce::MessageBoxButtonRole::cancel))
                    .withAssociatedComponent (this),
                [this] (int button) { if (button == 1) deletePattern(); });
        }

        void deletePattern()
        {
            project.removePattern (currentPattern);
            showPattern (juce::jmin (currentPattern, static_cast<int> (project.patterns.size()) - 1));
        }

        //==============================================================================
        /** Follows a change made with either set of controls. */
        void mixerChanged (int channel, const MixerControls& controls)
        {
            controls.writeTo (project.channels[static_cast<size_t> (channel)]);
            applyMixer (channel);
        }

        /** Makes the engine and both sets of controls match the project. */
        void applyMixer (int channel)
        {
            const auto& settings = project.channels[static_cast<size_t> (channel)];
            channelRack.setMixer (channel, settings);
            mixer.setChannel (channel, settings);

            if (playback != nullptr)
            {
                playback->setVolumeDb (channel, static_cast<float> (settings.volumeDb));
                playback->setPan (channel, static_cast<float> (settings.pan));
                playback->setMuted (channel, settings.muted);
                playback->setSoloed (channel, settings.soloed);
            }
        }

        void applyMasterVolume()
        {
            mixer.setMasterVolumeDb (project.masterVolumeDb);

            if (playback != nullptr)
                playback->setMasterVolumeDb (static_cast<float> (project.masterVolumeDb));
        }

        void chooseSample (int lane)
        {
            openChooser ("Load " + juce::String (BeatProject::getChannelName (lane)) + " Sample",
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

                             project.channels[static_cast<size_t> (lane)].sample = file;
                             channelRack.setSample (lane, file);
                             showStatus ("Loaded " + file.getFileName(), false);
                             playbackIsStale = true;
                         },
                         "*.wav");
        }

        /** What Play plays, or the preview while there is one. */
        Sequence getSequence()
        {
            if (preview)
            {
                BeatProject previewed;
                preview->replaceIn (previewed);
                return previewed.playlist.empty() ? Sequence::fromPattern (previewed.patterns.front()) : Sequence::fromSong (previewed);
            }

            return songMode ? Sequence::fromSong (project) : Sequence::fromPattern (getPattern());
        }

        /** Makes playback match the pattern, samples and tempo now. */
        void updatePlayback()
        {
            playbackIsStale = false;

            if (playback == nullptr)
                return;

            const auto sequence = getSequence();
            sequenceLength = sequence.lengthTicks;
            const auto result = playback->update (sequence);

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
                             auto loaded = getProject();   // what an older, pattern-only file leaves unchanged
                             const auto result = ProjectSerializer::loadFromFile (file, loaded, currentPattern);

                             if (result.failed())
                             {
                                 showStatus ("Open failed: " + result.getErrorMessage(), true);
                                 return;
                             }

                             const auto missing = setProject (loaded);
                             showProjectName (file);

                             showStatus (missing.isEmpty() ? "Opened " + file.getFileName()
                                                           : "Opened " + file.getFileName() + ". Missing: "
                                                                 + missing.joinIntoString (", "),
                                         ! missing.isEmpty());
                         });
        }

        BeatProject getProject()
        {
            auto result = project;
            result.tempoBpm = tempo.getValue();

            if (plugins != nullptr)
                plugins->writeTo (result);

            return result;
        }

        /** Returns the names of the samples and plugins that could not be loaded. */
        juce::StringArray setProject (const BeatProject& newProject)
        {
            juce::StringArray missing;

            const bool keepsPattern = currentPattern < static_cast<int> (newProject.patterns.size())
                                        && project.patterns.size() == newProject.patterns.size();
            project = newProject;
            showPattern (keepsPattern ? currentPattern : 0);
            playlist.setStartBar (0);
            setSongMode (! project.playlist.empty());
            tempo.setValue (project.tempoBpm);
            applyMasterVolume();

            for (int lane = 0; lane < BeatProject::numChannels; ++lane)
            {
                const auto& channel = project.channels[static_cast<size_t> (lane)];
                const bool isReadable = playback != nullptr ? playback->restoreSample (lane, channel.sample)
                                                            : channel.sample == juce::File() || channel.sample.existsAsFile();

                applyMixer (lane);
                channelRack.setSample (lane, channel.sample, ! isReadable);

                if (! isReadable)
                    missing.add (channel.sample.getFileName());
            }

            if (plugins != nullptr)
            {
                missing.addArray (plugins->restore (project));
                pluginPanel->refresh();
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

            auto content = std::make_unique<ExportOptionsComponent> (exportOptions, getPattern().name, ! project.playlist.empty(),
                                                                     [this] (const ExportOptions& options)
            {
                exportOptions = options;
                exportOptions.patternIndex = currentPattern;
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
                                 for (const auto& stem : BeatExporter::getStemFiles (getProject(), file, exportOptions))
                                     if (stem.exists())
                                         existing.add (stem.getFileName());

                             if (existing.isEmpty())
                             {
                                 startExport (file);
                                 return;
                             }

                             question = juce::AlertWindow::showScopedAsync (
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
        BeatProject project;                // its tempo and plugins are only up to date in the copy from getProject()
        int currentPattern = 0;
        bool songMode = false;
        int sequenceLength = 0;             // of what plays now
        std::unique_ptr<PatternPlayback> playback;
        std::unique_ptr<PluginRack> plugins;
        std::unique_ptr<juce::Component> pluginManagerWindow;
        bool playbackIsStale = true;        // the timer updates it, which limits the rate while dragging
        juce::String lastPlaybackMessage;
        static constexpr auto exportText = "Export WAV...";
        juce::TextButton exportButton { exportText };
        juce::TextButton saveButton { "Save Beat" }, loadButton { "Open Beat" };
        juce::TextButton patternModeButton { "Pattern" }, songModeButton { "Song" };
        juce::TextButton pianoRollButton { "Piano Roll" }, playlistButton { "Playlist" }, mixerButton { "Mixer" }, coProducerButton { "Co-Producer" };
        juce::ComboBox patternSelector;
        juce::TextButton addPatternButton { "+" }, copyPatternButton { "Copy" }, deletePatternButton { "Delete" };
        juce::TextButton nudgeDown { "-" }, nudgeUp { "+" };
        IconButton playButton { "Play", Studio::Icon::play }, stopButton { "Stop", Studio::Icon::stop };
        BpmReadout tempo;
        EngineStatusBadge engineBadge;
        juce::Label statusLabel;
        std::unique_ptr<juce::FileChooser> chooser;

        std::array<int, 4> separators {};
        juce::TooltipWindow tooltips { this };
        juce::Label titleLabel, projectLabel;
        ChannelRackComponent channelRack;
        StepEditorComponent stepEditor;
        PianoRollComponent pianoRoll;
        PlaylistComponent playlist;
        MixerComponent mixer;
        std::unique_ptr<PluginPanel> pluginPanel;
        CoProducerPanel coProducer;
        std::optional<GeneratedBeat> preview;       // plays instead of the project

        BeatExporter exporter;
        ExportOptions exportOptions;
        juce::ScopedMessageBox question;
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
            setResizeLimits (1040, 720, 10000, 10000);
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

    bool moreThanOneInstanceAllowed() override             { return true; }

    void initialise (const juce::String& commandLine) override
    {
        // The engine launches this program again to scan plugins. That copy has no window.
        if (te::PluginManager::startChildProcessPluginScan (commandLine))
            return;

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
