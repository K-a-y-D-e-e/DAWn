#include "TestHelpers.h"
#include "BeatExporter.h"
#include "BassPlugin.h"
#include "PianoPlugin.h"
#include "PluginRack.h"

class PluginTests  : public juce::UnitTest
{
public:
    PluginTests()  : juce::UnitTest ("Plugins", "AIDrivenDAW") {}

    void runTest() override
    {
        const TestHelpers::TemporaryFolder temp;

        BeatPattern beat;
        beat.drums.setStep (0, 0, { true, 127, 0 });
        const auto kick = TestHelpers::writeSample (temp.folder.getChildFile ("kick.wav"), 0.5f, 3.0);

        beginTest ("Plugins that have not been scanned stay in the project as missing");
        {
            TestHelpers::TestEngine host;
            host.engine.getPluginManager().knownPluginList.clear();
            PatternPlayback playback (*host.edit);
            PluginRack rack (*host.edit, playback);

            juce::PluginDescription unknown;
            unknown.name = "Unknown";
            unknown.pluginFormatName = "VST3";
            unknown.uniqueId = 1234;
            unknown.fileOrIdentifier = TEST_EFFECT_PLUGIN;    // a file in a project is not a reason to load it

            expect (rack.addEffect (0, unknown).failed());
            expect (rack.getEffects (0).empty());

            BeatProject project;
            project.channels[0].effects = { { unknown, "4.ABCD", true } };
            project.channels[BeatProject::melodyChannel].instrument = PluginState { unknown, "4.ABCD", false };
            expect (rack.restore (project) == juce::StringArray ("Unknown"));

            BeatProject saved;
            rack.writeTo (saved);
            expectEquals (static_cast<int> (saved.channels[0].effects.size()), 1);
            expect (saved.channels[0].effects[0].bypassed && saved.channels[0].effects[0].state == "4.ABCD");
            expect (saved.channels[BeatProject::melodyChannel].instrument.has_value());
        }

        TestHelpers::TestEngine host;
        const auto effect = scan (host.engine, TEST_EFFECT_PLUGIN);
        const auto synth = scan (host.engine, TEST_SYNTH_PLUGIN);
        expect (! effect.isInstrument && synth.isInstrument);

        beginTest ("Effects are heard, and can be bypassed, moved and removed during playback");
        {
            TestHelpers::OfflineDevice device (host.engine);
            const auto edit = tracktion::Edit::createSingleTrackEdit (host.engine);
            PatternPlayback playback (*edit);
            PluginRack rack (*edit, playback);
            playback.setMasterVolumeDb (0.0f);
            playback.setSample (0, kick);
            playback.update (Sequence::fromPattern (beat));
            device.play (0.2);
            edit->getTransport().play (false);
            expectLevel (device, 0.5f);

            expectOk (rack.addEffect (0, effect));
            expectLevel (device, 0.25f);

            expectOk (rack.addEffect (PluginRack::masterChannel, effect));
            expectLevel (device, 0.125f);

            rack.setBypassed (0, 0, true);
            expectLevel (device, 0.25f);
            rack.setBypassed (0, 0, false);

            // The plugin that is moved keeps its settings.
            expectOk (rack.addEffect (0, effect));
            setGain (rack.getEffects (0)[1], 1.0f);
            const auto moved = rack.getEffects (0)[1].plugin;
            rack.moveEffect (0, 1, 0);
            expect (rack.getEffects (0)[0].plugin == moved);
            expectLevel (device, 0.125f);

            auto& track = *tracktion::getAudioTracks (*edit)[0];
            expect (track.pluginList.indexOf (moved.get()) == 0);
            expect (track.pluginList.indexOf (track.getVolumePlugin()) == 2);

            rack.removeEffect (0, 1);
            expectLevel (device, 0.25f);
            rack.removeEffect (PluginRack::masterChannel, 0);
            expectLevel (device, 0.5f);

            for (int i = 1; i < PluginRack::maxEffects; ++i)
                expectOk (rack.addEffect (0, effect));

            expect (rack.addEffect (0, effect).failed());
            edit->getTransport().stop (false, false);
        }

        beginTest ("An instrument plays the melody, and the built-in synth returns without it");
        {
            TestHelpers::OfflineDevice device (host.engine);
            const auto edit = tracktion::Edit::createSingleTrackEdit (host.engine);
            PatternPlayback playback (*edit);
            PluginRack rack (*edit, playback);
            playback.setMasterVolumeDb (0.0f);
            playback.restoreSample (0, {});

            BeatPattern melody;
            melody.melody.notes = { { 0, 3840, 36, 100 } };
            playback.update (Sequence::fromPattern (melody));

            expectOk (rack.setInstrument (BeatProject::melodyChannel, synth));
            setGain (*rack.getInstrument (BeatProject::melodyChannel), 0.3f);
            device.play (0.2);
            edit->getTransport().setPosition ({});
            edit->getTransport().play (false);
            expectLevel (device, 0.3f);

            auto& list = tracktion::getAudioTracks (*edit)[BeatProject::melodyChannel]->pluginList;
            const int withPlugin = list.size();
            rack.removeInstrument (BeatProject::melodyChannel);
            expectEquals (list.size(), withPlugin);
            expect (list.findFirstPluginOfType<BassPlugin>() != nullptr);

            // The piano channel has an instrument of its own, and its grand piano waits until it is needed.
            auto& pianoList = tracktion::getAudioTracks (*edit)[BeatProject::pianoChannel]->pluginList;
            expectOk (rack.setInstrument (BeatProject::pianoChannel, synth));
            expect (! rack.getInstrument (BeatProject::melodyChannel).has_value());
            expect (list.findFirstPluginOfType<BassPlugin>() != nullptr);
            melody.piano = { { 0, 3840, 60, 100 } };
            playback.update (Sequence::fromPattern (melody));
            expect (pianoList.findFirstPluginOfType<PianoPlugin>() == nullptr);
            rack.removeInstrument (BeatProject::pianoChannel);
            expect (pianoList.findFirstPluginOfType<PianoPlugin>() == nullptr);
            expect (! playback.update (Sequence::fromPattern (melody)).isError);
            expect (pianoList.findFirstPluginOfType<PianoPlugin>() != nullptr);
            edit->getTransport().stop (false, false);
        }

        beginTest ("Exports use the plugins as they are set, and stay in time");
        {
            const auto edit = tracktion::Edit::createSingleTrackEdit (host.engine);
            PatternPlayback playback (*edit);
            PluginRack rack (*edit, playback);
            expectOk (rack.addEffect (0, effect));
            expectOk (rack.addEffect (PluginRack::masterChannel, effect));
            expectOk (rack.setInstrument (BeatProject::melodyChannel, synth));
            setGain (rack.getEffects (0)[0], 0.8f);
            setGain (*rack.getInstrument (BeatProject::melodyChannel), 0.4f);

            BeatProject project;
            project.masterVolumeDb = 0.0;
            project.channels[0].sample = TestHelpers::writeSample (temp.folder.getChildFile ("short.wav"), 0.5f, 0.01);
            project.patterns[0].drums.setStep (0, 4, { true, 127, 0 });                 // at 0.5 s
            project.patterns[0].melody.notes = { { 1920, 960, 36, 100 } };             // 1 to 1.5 s
            project.channels[BeatProject::melodyChannel].sample = temp.folder.getChildFile ("unused and missing.wav");
            rack.writeTo (project);

            ExportOptions options;
            options.repeats = 1;
            options.includeStems = true;
            options.letTailsRingOut = false;
            const auto master = temp.folder.getChildFile ("song.wav");
            const auto outcome = run (host.engine, project, master, options);
            expectEquals (outcome.files.size(), 3);

            // The master's effect halves the mix, but not the stems.
            for (const auto& [fileName, factor] : { std::pair ("song.wav", 0.5f), std::pair ("song - Kick.wav", 1.0f) })
            {
                const auto audio = readLeft (temp.folder.getChildFile (fileName));
                const auto hits = TestHelpers::findHits (audio);
                expectEquals (static_cast<int> (audio.size()), 96000);
                expect (! hits.empty());

                if (! hits.empty())
                    expectWithinAbsoluteError (hits[0], 24000, 1);

                expectWithinAbsoluteError (audio[24240], 0.5f * 0.8f * factor, 0.001f);
            }

            const auto bass = readLeft (temp.folder.getChildFile ("song - 808 Bass.wav"));
            expectWithinAbsoluteError (bass[60000], 0.4f, 0.001f);
            expectWithinAbsoluteError (bass[47000], 0.0f, 0.001f);
            expectWithinAbsoluteError (bass[73000], 0.0f, 0.001f);

            // A missing plugin would change the sound, unless it is bypassed.
            project.channels[0].effects[0].description.name = "Gone";
            BeatExporter exporter (host.engine);
            expect (exporter.start (project, master, options, [] (const auto&) {}).getErrorMessage().contains ("Gone"));
            expect (! exporter.isRunning());
            project.channels[0].effects[0].bypassed = true;
            run (host.engine, project, master, options);
        }
    }

private:
    juce::PluginDescription scan (tracktion::Engine& engine, const juce::String& file)
    {
        auto& manager = engine.getPluginManager();
        juce::OwnedArray<juce::PluginDescription> found;

        for (auto* format : manager.pluginFormatManager.getFormats())
            if (format->getName() == "VST3")
                manager.knownPluginList.scanAndAddFile (file, false, found, *format);

        expectEquals (found.size(), 1, "Cannot scan " + file);
        return found.isEmpty() ? juce::PluginDescription() : *found[0];
    }

    static void setGain (const PluginRack::Slot& slot, float gain)
    {
        for (auto* parameter : slot.plugin->getWrappedAudioProcessor()->getParameters())
            if (parameter->getName (50) == "Gain")
                parameter->setValueNotifyingHost (gain);
    }

    /** Lets a change take effect, and then measures. */
    void expectLevel (TestHelpers::OfflineDevice& device, float level)
    {
        device.play (0.1);
        expectWithinAbsoluteError (device.play (0.02).back(), level, 0.002f);
    }

    void expectOk (const juce::Result& result)    { expect (result.wasOk(), result.getErrorMessage()); }

    BeatExporter::Outcome run (tracktion::Engine& engine, const BeatProject& project, const juce::File& file, const ExportOptions& options)
    {
        BeatExporter exporter (engine);
        BeatExporter::Outcome outcome;
        bool isFinished = false;
        expectOk (exporter.start (project, file, options, [&] (const auto& o) { outcome = o; isFinished = true; }));

        for (int i = 0; i < 2000 && exporter.isRunning(); ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);

        expect (isFinished);
        expectOk (outcome.result);
        return outcome;
    }

    static std::vector<float> readLeft (const juce::File& file)
    {
        const std::unique_ptr<juce::AudioFormatReader> reader (
            juce::WavAudioFormat().createReaderFor (file.createInputStream().release(), true));

        if (reader == nullptr)
            return std::vector<float> (96000);

        juce::AudioBuffer<float> buffer (2, static_cast<int> (reader->lengthInSamples));
        reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
        return { buffer.getReadPointer (0), buffer.getReadPointer (0) + buffer.getNumSamples() };
    }
};

static PluginTests pluginTests;
