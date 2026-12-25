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
            expect (file.replaceWithText (PatternSerializer::toJson (original.pattern)));

            BeatProject loaded;
            loaded.tempoBpm = 91.0;
            loaded.channels[2].sample = kick;
            expectOk (ProjectSerializer::loadFromFile (file, loaded));

            expect (loaded.pattern.getStep (1, 4).enabled);
            expectEquals (loaded.tempoBpm, 91.0);
            expect (loaded.channels[2].sample == kick);
        }

        beginTest ("A project from before the piano roll opens without a melody");
        {
            auto json = juce::JSON::parse (ProjectSerializer::toJson (original, projectFile));
            json.getDynamicObject()->removeProperty ("melody");
            json["channels"].getArray()->removeLast();

            BeatProject loaded;
            expectOk (ProjectSerializer::fromJson (juce::JSON::toString (json), projectFile, loaded));
            expect (loaded.melody == Melody());
        }

        beginTest ("Invalid files are rejected and change nothing");
        {
            const auto valid = ProjectSerializer::toJson (original, projectFile);

            const std::pair<const char*, const char*> edits[]
            {
                { "\"tempo_bpm\": 143.0", "\"tempo_bpm\": 1000" },
                { "\"tempo_bpm\": 143.0", "\"tempo_bpm\": \"fast\"" },
                { "\"version\": 1", "\"version\": 2" },
                { "ai-daw.project", "something-else" },
                { "\"volume_db\": -7.5", "\"volume_db\": 40" },
                { "\"pan\": -0.25", "\"pan\": -2" },
                { "\"muted\": true", "\"muted\": 1" },
                { "\"id\": \"snare\"", "\"id\": \"kick\"" },
                { "\"id\": \"snare\"", "\"id\": \"cowbell\"" },
                { "\"bars\": 4", "\"bars\": 9" },
                { "\"duration_ticks\": 960", "\"duration_ticks\": 0" },
                { "\"note\": 127", "\"note\": 128" },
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
        p.pattern.setSwingPercent (58.0);
        p.pattern.setStep (0, 0, { true, 120, 0 });
        p.pattern.setStep (1, 4, { true, 90, -17 });
        p.pattern.setStep (3, 15, { true, 1, 239 });
        p.melody.bars = 4;
        p.melody.notes = { { 0, 960, 36, 100 }, { 15359, 1, 127, 1 } };
        p.channels[BeatProject::melodyChannel] = { kick, -3.0, 0.5, false, false };
        p.channels[0] = { kick, -7.5, -0.25, true, false };
        p.channels[1] = { missing, 6.0, 1.0, false, true };
        return p;
    }

    void expectOk (const juce::Result& result)    { expect (result.wasOk(), result.getErrorMessage()); }

    void expectSame (const BeatProject& a, const BeatProject& b)
    {
        expectEquals (a.tempoBpm, b.tempoBpm);
        expectEquals (PatternSerializer::toJson (a.pattern), PatternSerializer::toJson (b.pattern));

        expect (a.melody == b.melody);

        for (size_t i = 0; i < a.channels.size(); ++i)
        {
            const auto& x = a.channels[i];
            const auto& y = b.channels[i];
            expect (x.sample == y.sample, x.sample.getFullPathName());
            expectEquals (x.volumeDb, y.volumeDb);
            expectEquals (x.pan, y.pan);
            expect (x.muted == y.muted && x.soloed == y.soloed);
        }
    }
};

static ProjectSerializerTests projectSerializerTests;
