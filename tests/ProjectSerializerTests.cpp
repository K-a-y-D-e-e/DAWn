#include "TestHelpers.h"
#include "PatternSerializer.h"
#include "ProjectSerializer.h"

class ProjectSerializerTests  : public juce::UnitTest
{
public:
    ProjectSerializerTests()  : juce::UnitTest ("Project files", "AIDrivenDAW") {}

    void runTest() override
    {
        const TestHelpers::TemporaryFolder temp;
        const auto projectFile = temp.folder.getChildFile ("song/beat.json");
        projectFile.getParentDirectory().createDirectory();
        const auto kick = TestHelpers::writeSample (temp.folder.getChildFile ("song/samples/kick.wav"), 0.5f, 0.01);

        const auto original = makeProject (kick, temp.folder.getChildFile ("elsewhere/gone.wav"));

        beginTest ("Everything survives a save and reload");
        {
            expect (ProjectSerializer::saveToFile (original, projectFile).wasOk());

            BeatProject loaded;
            expectOk (ProjectSerializer::loadFromFile (projectFile, loaded));
            expectSame (loaded, original);
        }

        beginTest ("A moved project folder finds its own samples");
        {
            const auto moved = temp.folder.getChildFile ("moved");
            expect (projectFile.getParentDirectory().moveFileTo (moved));

            BeatProject loaded;
            expectOk (ProjectSerializer::loadFromFile (moved.getChildFile ("beat.json"), loaded));
            expect (loaded.channels[0].sample == moved.getChildFile ("samples/kick.wav"));
        }

        beginTest ("A sample path from another operating system is kept as missing");
        {
           #if JUCE_WINDOWS
            const juce::String foreignPath ("/home/me/clap.wav");
           #else
            const juce::String foreignPath ("C:\\Beats\\clap.wav");
           #endif

            auto json = juce::JSON::parse (ProjectSerializer::toJson (original, projectFile));
            auto* sample = new juce::DynamicObject();
            sample->setProperty ("path", foreignPath);
            json["channels"][0].getDynamicObject()->setProperty ("sample", juce::var (sample));

            BeatProject loaded;
            expectOk (ProjectSerializer::fromJson (juce::JSON::toString (json), projectFile, loaded));
            expectEquals (loaded.channels[0].sample.getFileName(), juce::String ("clap.wav"));
        }

        beginTest ("An older pattern file replaces only the pattern");
        {
            const auto file = temp.folder.getChildFile ("pattern.json");
            expect (file.replaceWithText (PatternSerializer::toJson (original.patterns[0].drums)));

            BeatProject loaded;
            loaded.tempoBpm = 91.0;
            loaded.channels[2].sample = kick;
            expectOk (ProjectSerializer::loadFromFile (file, loaded));

            expect (loaded.patterns[0].drums.getStep (1, 4).enabled);
            expectEquals (loaded.tempoBpm, 91.0);
            expect (loaded.channels[2].sample == kick);
        }

        beginTest ("Projects from before the playlist and the piano roll open");
        {
            auto json = juce::JSON::parse (ProjectSerializer::toJson (original, projectFile));
            const auto first = json["patterns"][0];
            auto* root = json.getDynamicObject();
            root->setProperty ("version", 1);
            root->setProperty ("pattern", first["drums"]);
            root->setProperty ("melody", first["melody"]);
            root->removeProperty ("patterns");
            root->removeProperty ("playlist");
            root->removeProperty ("master_volume_db");
            root->removeProperty ("master_effects");

            for (auto& channel : *json["channels"].getArray())
            {
                channel.getDynamicObject()->removeProperty ("effects");
                channel.getDynamicObject()->removeProperty ("instrument");
            }

            BeatProject withMelody;
            expectOk (ProjectSerializer::fromJson (juce::JSON::toString (json), projectFile, withMelody));
            expect (withMelody.patterns[0].melody == original.patterns[0].melody);
            expect (withMelody.patterns[0].drums.getStep (1, 4).enabled);
            expectEquals (withMelody.masterVolumeDb, BeatProject::defaultMasterVolumeDb);
            expect (withMelody.patterns.size() == 1 && withMelody.playlist.empty());

            root->removeProperty ("melody");
            json["channels"].getArray()->removeLast();

            BeatProject loaded;
            expectOk (ProjectSerializer::fromJson (juce::JSON::toString (json), projectFile, loaded));
            expect (loaded.patterns[0].melody == Melody());
        }

        beginTest ("A single pitch bend is a jump, and an empty list is none");
        {
            const auto load = [&] (const juce::String& bends)
            {
                auto text = ProjectSerializer::toJson (original, projectFile);
                const int start = text.indexOf ("\"pitch_bend\": ") + 14;
                const int end = text.indexOf (start, "]") + 1;
                BeatProject loaded;
                expectOk (ProjectSerializer::fromJson (text.replaceSection (start, end - start, bends), projectFile, loaded));
                return loaded.patterns[0].melody.notes[0];
            };

            const auto jump = load (R"([{ "offset_ticks": 480, "value": 4096 }])");
            expect (jump.glideSemitones == 6 && jump.glideStartTick == 480 && jump.glideLengthTicks == 0);
            expect (load ("[]") == MelodyNote { 0, 960, 36, 100 });
        }

        beginTest ("Files from before the piano and melody channels can be opened");
        {
            auto json = juce::JSON::parse (ProjectSerializer::toJson (original, projectFile));
            json["patterns"][0].getDynamicObject()->removeProperty ("piano");
            json["patterns"][0].getDynamicObject()->removeProperty ("lead");
            json["channels"].getArray()->removeRange (BeatProject::pianoChannel, 2);
            BeatProject loaded;
            expectOk (ProjectSerializer::fromJson (juce::JSON::toString (json), projectFile, loaded));
            expect (loaded.patterns[0].piano.empty() && loaded.patterns[0].lead.empty());
            expect (loaded.patterns[0].melody == original.patterns[0].melody);
            expectEquals (loaded.channels[BeatProject::pianoChannel].volumeDb, 0.0);
        }

        beginTest ("Invalid files are rejected and change nothing");
        {
            const auto valid = ProjectSerializer::toJson (original, projectFile);

            const std::pair<const char*, const char*> edits[]
            {
                { "\"tempo_bpm\": 143.0", "\"tempo_bpm\": 1000" },
                { "\"tempo_bpm\": 143.0", "\"tempo_bpm\": \"fast\"" },
                { "\"version\": 2", "\"version\": 3" },
                { "\"pattern\": 1", "\"pattern\": 2" },
                { "\"track\": 7", "\"track\": 8" },
                { "\"start_bar\": 255", "\"start_bar\": 256" },
                { "\"playlist\"", "\"plylist\"" },
                { "\"name\": \"Hook\"", "\"name\": 5" },
                { "ai-daw.project", "something-else" },
                { "\"volume_db\": -7.5", "\"volume_db\": 40" },
                { "\"master_volume_db\": -4.5", "\"master_volume_db\": 7" },
                { "\"unique_id\": \"fedcba98\"", "\"unique_id\": \"plugin\"" },
                { "\"name\": \"Big Reverb\"", "\"name\": 5" },
                { "\"state\": \"8.", "\"state\": \"x" },
                { "\"bypassed\": false", "\"bypassed\": 0" },
                { "\"pan\": -0.25", "\"pan\": -2" },
                { "\"muted\": true", "\"muted\": 1" },
                { "\"id\": \"snare\"", "\"id\": \"kick\"" },
                { "\"id\": \"snare\"", "\"id\": \"cowbell\"" },
                { "\"bars\": 4", "\"bars\": 9" },
                { "\"duration_ticks\": 960", "\"duration_ticks\": 0" },
                { "\"note\": 127", "\"note\": 128" },
                { "\"offset_ticks\": 480", "\"offset_ticks\": 721" },
                { "\"value\": 0", "\"value\": 5" },
                { "\"value\": -4779", "\"value\": -9000" },
                { "\"start_tick\": 15359", "\"start_tick\": -1" },
                { "\"swing_percent\": 58.0", "\"swing_percent\": 90" }
            };

            for (const auto& [from, to] : edits)
            {
                const auto broken = valid.replaceFirstOccurrenceOf (from, to);
                expect (broken != valid, juce::String ("Test edit does not apply: ") + from);

                BeatProject loaded;
                loaded.tempoBpm = 77.0;
                expect (ProjectSerializer::fromJson (broken, projectFile, loaded).failed(), to);
                expectEquals (loaded.tempoBpm, 77.0);
            }

            BeatProject loaded;
            expect (ProjectSerializer::fromJson (valid + "{}", projectFile, loaded).failed());
            expect (ProjectSerializer::fromJson ("[]", projectFile, loaded).failed());
        }
    }

private:
    static BeatProject makeProject (const juce::File& kick, const juce::File& missing)
    {
        BeatProject p;
        p.tempoBpm = 143.0;
        p.masterVolumeDb = -4.5;
        p.patterns[0].drums.setSwingPercent (58.0);
        p.patterns[0].drums.setStep (0, 0, { true, 120, 0 });
        p.patterns[0].drums.setStep (1, 4, { true, 90, -17 });
        p.patterns[0].drums.setStep (3, 15, { true, 1, 239 });
        p.patterns[0].melody.bars = 4;
        p.patterns[0].melody.notes = { { 0, 960, 36, 100 }, { 15359, 1, 127, 1 } };
        p.patterns[0].melody.notes[0].setGlide (-7);
        p.patterns[0].lead = { { 240, 480, 72, 90 }, { 720, 240, 75, 70 } };
        p.patterns[0].piano = { { 480, 960, 60, 80 }, { 480, 960, 63, 75 } };
        p.patterns.push_back ({ "Hook", {}, { 2, { { 0, 240, 40, 90 } } } });
        p.patterns[1].drums.setStep (2, 2, { true, 77, 0 });
        p.playlist = { { 1, 7, 255 }, { 0, 0, 0 } };
        p.channels[BeatProject::melodyChannel] = { kick, -3.0, 0.5, false, false };
        p.channels[0] = { kick, -7.5, -0.25, true, false };
        p.channels[1] = { missing, 6.0, 1.0, false, true };

        PluginState plugin;
        plugin.description.pluginFormatName = "VST3";
        plugin.description.name = "Big Reverb";
        plugin.description.manufacturerName = "Someone";
        plugin.description.uniqueId = static_cast<int> (0xfedcba98);
        plugin.description.fileOrIdentifier = "C:\\VST3\\Big Reverb.vst3";
        plugin.state = juce::MemoryBlock ("settings", 8).toBase64Encoding();
        p.channels[2].effects = { plugin, plugin };
        p.channels[2].effects[1].bypassed = true;
        p.channels[BeatProject::melodyChannel].instrument = plugin;
        p.channels[BeatProject::leadChannel] = { missing, -9.0, 0.25, false, false, {}, plugin };
        p.channels[BeatProject::pianoChannel] = { {}, 2.0, -0.5, false, true, { plugin }, plugin };
        p.masterEffects = { plugin };
        return p;
    }

    void expectSame (const PluginState& a, const PluginState& b)
    {
        expectEquals (a.description.name, b.description.name);
        expectEquals (a.description.pluginFormatName, b.description.pluginFormatName);
        expectEquals (a.description.manufacturerName, b.description.manufacturerName);
        expectEquals (a.description.uniqueId, b.description.uniqueId);
        expectEquals (a.description.fileOrIdentifier, b.description.fileOrIdentifier);
        expectEquals (a.state, b.state);
        expect (a.bypassed == b.bypassed);
    }

    void expectSame (const std::vector<PluginState>& a, const std::vector<PluginState>& b)
    {
        expectEquals (static_cast<int> (a.size()), static_cast<int> (b.size()));

        for (size_t i = 0; i < juce::jmin (a.size(), b.size()); ++i)
            expectSame (a[i], b[i]);
    }

    void expectOk (const juce::Result& result)    { expect (result.wasOk(), result.getErrorMessage()); }

    void expectSame (const BeatProject& a, const BeatProject& b)
    {
        expectEquals (a.tempoBpm, b.tempoBpm);
        expectEquals (a.masterVolumeDb, b.masterVolumeDb);
        expectSame (a.masterEffects, b.masterEffects);
        expect (a.playlist == b.playlist);
        expectEquals (static_cast<int> (a.patterns.size()), static_cast<int> (b.patterns.size()));

        for (size_t i = 0; i < juce::jmin (a.patterns.size(), b.patterns.size()); ++i)
        {
            expectEquals (a.patterns[i].name, b.patterns[i].name);
            expectEquals (PatternSerializer::toJson (a.patterns[i].drums), PatternSerializer::toJson (b.patterns[i].drums));
            expect (a.patterns[i].melody == b.patterns[i].melody);
            expect (a.patterns[i].piano == b.patterns[i].piano);
            expect (a.patterns[i].lead == b.patterns[i].lead);
        }

        for (size_t i = 0; i < a.channels.size(); ++i)
        {
            const auto& x = a.channels[i];
            const auto& y = b.channels[i];
            expect (x.sample == y.sample, x.sample.getFullPathName());
            expectEquals (x.volumeDb, y.volumeDb);
            expectEquals (x.pan, y.pan);
            expect (x.muted == y.muted && x.soloed == y.soloed);
            expectSame (x.effects, y.effects);
            expect (x.instrument.has_value() == y.instrument.has_value());

            if (x.instrument && y.instrument)
                expectSame (*x.instrument, *y.instrument);
        }
    }
};

static ProjectSerializerTests projectSerializerTests;
