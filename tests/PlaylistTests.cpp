#include "TestHelpers.h"
#include "PatternPlayback.h"

class PlaylistTests  : public juce::UnitTest
{
public:
    PlaylistTests()  : juce::UnitTest ("Playlist", "AIDrivenDAW") {}

    void runTest() override
    {
        beginTest ("A song has every pattern at its place");
        {
            BeatProject project;
            project.patterns[0].drums.setStep (0, 0, { true, 90, 0 });
            project.patterns[0].melody.bars = 2;
            project.patterns[0].melody.notes = { { 0, 7680, 36, 100 } };
            project.patterns.push_back ({ "Pattern 2", {}, { 1, { { 0, 480, 36, 80 }, { 960, 960, 43, 80 } } } });
            project.patterns[1].drums.setStep (0, 0, { true, 120, 0 });
            project.playlist = { { 1, 1, 1 }, { 0, 0, 0 } };

            const auto song = Sequence::fromSong (project);
            expectEquals (song.lengthTicks, 7680);

            // At the second bar both patterns have a kick, and the louder one is kept.
            expectEquals (static_cast<int> (song.hits[0].size()), 2);
            expect (song.hits[0][0].tick == 0 && song.hits[0][0].velocity == 90);
            expect (song.hits[0][1].tick == 3840 && song.hits[0][1].velocity == 120);

            // The long note stops where the other pattern plays the same key.
            const std::vector<MelodyNote> expected { { 0, 3840, 36, 100 }, { 3840, 480, 36, 80 }, { 4800, 960, 43, 80 } };
            expect (song.notes == expected);

            // Of two notes that start together, the longer one is kept, whichever clip comes first.
            project.patterns[1].melody.notes = { { 0, 960, 36, 80 } };
            project.playlist = { { 1, 0, 0 }, { 0, 1, 0 } };
            expect (Sequence::fromSong (project).notes == std::vector<MelodyNote> { { 0, 7680, 36, 100 } });

            project.playlist.clear();
            expectEquals (Sequence::fromSong (project).lengthTicks, 0);
        }

        beginTest ("Deleting a pattern keeps the other clips on their patterns");
        {
            BeatProject project;
            project.patterns = { { "A", {}, {} }, { "B", {}, {} }, { "C", {}, {} } };
            project.playlist = { { 0, 0, 0 }, { 1, 0, 1 }, { 2, 0, 2 } };
            project.removePattern (1);

            const std::vector<PlaylistClip> expected { { 0, 0, 0 }, { 1, 0, 2 } };
            expect (project.playlist == expected);
            expect (project.patterns[1].name == "C");
        }

        beginTest ("A long song plays without Tracktion having to sort it");
        {
            const TestHelpers::TemporaryFolder temp;
            TestHelpers::TestEngine host;
            TestHelpers::OfflineDevice device (host.engine);
            PatternPlayback playback (*host.edit);
            playback.setSample (0, TestHelpers::writeSample (temp.folder.getChildFile ("kick.wav"), 0.5f, 0.01));

            BeatProject project;

            for (int step = 0; step < DrumPattern::numSteps; ++step)
                project.patterns[0].drums.setStep (0, step, { true, 100, 0 });

            for (int bar = 0; bar < 64; ++bar)
                project.playlist.push_back ({ 0, 0, bar });

            playback.update (Sequence::fromSong (project));

            // Sorting more than a thousand clips would block the message thread for seconds.
            auto& track = *tracktion::getAudioTracks (*host.edit)[0];
            const auto last = track.state.getChild (track.state.getNumChildren() - 1);
            expect (last.hasType (tracktion::IDs::OUTPUTDEVICES), last.getType().toString());
            expectEquals (track.getClips().size(), 1024);

            // Playback can start at any bar without losing the first hit.
            auto& transport = host.edit->getTransport();
            for (const double start : { 126.0, 0.0, 60.0 })
            {
                device.play (0.3);   // stopped, as before Play is pressed
                transport.setPosition (tracktion::TimePosition::fromSeconds (start));
                transport.play (false);
                const auto hits = TestHelpers::findHits (device.play (0.4));
                transport.stop (false, false);
                expectEquals (static_cast<int> (hits.size()), 4);

                if (! hits.empty())
                    expectWithinAbsoluteError (hits[0], 0, 1);
            }

            // The last bar of a nine-bar song, which differs from the first.
            project.patterns.push_back ({ "Pattern 2", {}, {} });
            project.patterns[1].drums.setStep (0, 4, { true, 100, 0 });
            project.playlist = { { 0, 0, 0 }, { 1, 0, 8 } };
            playback.update (Sequence::fromSong (project));
            device.play (0.3);
            transport.setPosition (tracktion::TimePosition::fromSeconds (16.0));
            transport.play (false);
            const auto hits = TestHelpers::findHits (device.play (2.1));
            const std::vector<int> expected { 24000, 96000 };
            expect (hits == expected);
        }
    }
};

static PlaylistTests playlistTests;
