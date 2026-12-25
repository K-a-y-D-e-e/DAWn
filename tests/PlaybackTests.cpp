#include "TestHelpers.h"
#include "PatternPlayback.h"

class PlaybackTests  : public juce::UnitTest
{
public:
    PlaybackTests()  : juce::UnitTest ("Playback", "AIDrivenDAW") {}

    void runTest() override
    {
        const TestHelpers::TemporaryFolder temp;
        const auto kick = TestHelpers::writeSample (temp.folder.getChildFile ("kick.wav"), 0.5f, 0.01);

        beginTest ("Restoring keeps unreadable samples assigned");
        {
            TestHelpers::TestEngine host;
            PatternPlayback playback (*host.edit);
            const auto missing = temp.folder.getChildFile ("missing.wav");

            expect (playback.restoreSample (0, kick));
            expect (! playback.restoreSample (1, missing));
            expect (playback.getSample (1) == missing);
            expect (playback.restoreSample (1, {}));
            expect (playback.getSample (1) == juce::File());

            expect (playback.setSample (0, missing).failed());
            expect (playback.getSample (0) == kick);
        }

        beginTest ("Steps are placed by tempo, swing and micro offset");
        {
            TestHelpers::TestEngine host;
            PatternPlayback playback (*host.edit);
            host.edit->tempoSequence.getTempo (0)->setBpm (125.0);   // a step is 0.12 s, a tick 0.5 ms
            expect (playback.setSample (0, kick).wasOk());

            DrumPattern pattern;
            pattern.setSwingPercent (60.0);          // odd steps 48 ticks late
            pattern.setEnabled (0, 0, true);
            pattern.setEnabled (0, 3, true);
            pattern.setEnabled (0, 4, true);
            pattern.setMicroOffsetTicks (0, 4, -20);
            expectEquals (playback.update (sequence (pattern)).message, juce::String());
            expectStarts (*host.edit, { 0.0, 0.384, 0.47 });

            host.edit->tempoSequence.getTempo (0)->setBpm (62.5);
            playback.update (sequence (pattern));
            expectStarts (*host.edit, { 0.0, 0.768, 0.94 });
        }

        beginTest ("Updating touches only what changed");
        {
            TestHelpers::TestEngine host;
            PatternPlayback playback (*host.edit);
            playback.setSample (0, kick);

            DrumPattern pattern;
            pattern.setEnabled (0, 0, true);
            pattern.setEnabled (0, 4, true);
            playback.update (sequence (pattern));
            const auto before = getClips (*host.edit);

            pattern.setVelocity (0, 0, 40);
            pattern.setEnabled (0, 8, true);
            pattern.setEnabled (0, 4, false);
            playback.update (sequence (pattern));
            const auto after = getClips (*host.edit);

            expectEquals (after.size(), 2);
            expect (after.contains (before[0]));
            expectWithinAbsoluteError (dynamic_cast<tracktion::AudioClipBase*> (before[0])->getGain(), 40.0f / 127.0f, 0.001f);

            const auto other = TestHelpers::writeSample (temp.folder.getChildFile ("other.wav"), 0.5f, 0.02);
            playback.setSample (0, other);
            playback.update (sequence (pattern));
            expectEquals (getClips (*host.edit).size(), 2);

            for (auto* clip : getClips (*host.edit))
                expect (dynamic_cast<tracktion::AudioClipBase*> (clip)->getOriginalFile() == other);

            playback.restoreSample (0, {});
            expect (playback.update (sequence (pattern)).message.contains ("Kick"));
            expect (getClips (*host.edit).isEmpty());

            playback.restoreSample (0, temp.folder.getChildFile ("missing.wav"));
            expect (playback.update (sequence (pattern)).isError);
        }

        beginTest ("The first hit is complete, and edits are heard while playing");
        {
            TestHelpers::TestEngine host;
            TestHelpers::OfflineDevice device (host.engine);
            PatternPlayback playback (*host.edit);
            playback.setSample (0, kick);

            // At 120 BPM a step is 6000 samples and the loop 96000.
            DrumPattern pattern;
            pattern.setEnabled (0, 0, true);
            pattern.setEnabled (0, 8, true);
            playback.update (sequence (pattern));

            device.play (0.5);   // stopped, as before Play is pressed

            auto& transport = host.edit->getTransport();
            transport.setPosition ({});
            transport.play (false);

            auto audio = device.play (1.5);
            pattern.setEnabled (0, 4, true);
            playback.update (sequence (pattern));
            const auto rest = device.play (2.5);
            audio.insert (audio.end(), rest.begin(), rest.end());
            transport.stop (false, false);

            // A sample is 480 samples long and none may lose its start.
            expectEquals (static_cast<int> (std::count_if (audio.begin(), audio.end(), [] (float x) { return std::abs (x) > 0.01f; })),
                          5 * 480);

            const auto hits = TestHelpers::findHits (audio);
            expectEquals (static_cast<int> (hits.size()), 5);

            if (hits.size() == 5)
            {
                const int expected[] { 0, 48000, 96000, 120000, 144000 };

                for (size_t i = 0; i < hits.size(); ++i)
                    expectWithinAbsoluteError (hits[i], expected[i], 1);
            }
        }

        beginTest ("Melody notes can be auditioned, and edits to them are heard while playing");
        {
            TestHelpers::TestEngine host;
            TestHelpers::OfflineDevice device (host.engine);
            PatternPlayback playback (*host.edit);
            expect (playback.setSample (BeatProject::melodyChannel,
                                        TestHelpers::writeSample (temp.folder.getChildFile ("808.wav"), 0.5f, 3.0)).wasOk());

            Melody melody;
            melody.notes = { { 0, 480, PatternPlayback::sampleRootNote, 127 } };
            playback.update (sequence ({}, melody));
            expect (TestHelpers::findHits (device.play (0.5)).empty());

            playback.audition (BeatProject::melodyChannel, PatternPlayback::sampleRootNote, 100);
            expectEquals (static_cast<int> (TestHelpers::findHits (device.play (0.2)).size()), 1);
            playback.stopAudition();
            device.play (0.2);
            expect (TestHelpers::findHits (device.play (0.2)).empty());

            // At 120 BPM a tick is 25 samples.
            auto& transport = host.edit->getTransport();
            transport.setPosition ({});
            transport.play (false);

            auto audio = device.play (1.0);
            melody.notes.push_back ({ 2880, 480, PatternPlayback::sampleRootNote, 127 });
            playback.update (sequence ({}, melody));
            const auto rest = device.play (0.9);
            audio.insert (audio.end(), rest.begin(), rest.end());
            transport.stop (false, false);

            const auto hits = TestHelpers::findHits (audio);
            expectEquals (static_cast<int> (hits.size()), 2);

            if (hits.size() == 2)
            {
                expectWithinAbsoluteError (hits[0], 0, 48);
                expectWithinAbsoluteError (hits[1], 72000, 48);
            }
        }

        beginTest ("Piano notes can be auditioned");
        {
            TestHelpers::TestEngine host;
            TestHelpers::OfflineDevice device (host.engine);
            PatternPlayback playback (*host.edit);
            playback.update (sequence ({}));
            playback.prepareInstrument (BeatProject::pianoChannel);
            device.play (0.2);
            playback.audition (BeatProject::pianoChannel, 60, 100);
            const auto held = device.play (0.5);
            playback.stopAudition();
            device.play (0.8);
            const auto released = device.play (0.1);
            const auto isLoud = [] (float x) { return std::abs (x) > 0.01f; };
            expect (std::any_of (held.end() - 4800, held.end(), isLoud));
            expect (std::none_of (released.begin(), released.end(), [] (float x) { return std::abs (x) > 0.0001f; }));
        }
    }

private:
    static Sequence sequence (const DrumPattern& drums, const Melody& melody = {})
    {
        return Sequence::fromPattern ({ "Pattern 1", drums, melody });
    }

    static juce::Array<tracktion::Clip*> getClips (tracktion::Edit& edit)
    {
        return tracktion::getAudioTracks (edit)[0]->getClips();
    }

    void expectStarts (tracktion::Edit& edit, std::vector<double> seconds)
    {
        const auto clips = getClips (edit);
        expectEquals (clips.size(), static_cast<int> (seconds.size()));

        for (int i = 0; i < juce::jmin (clips.size(), static_cast<int> (seconds.size())); ++i)
            expectWithinAbsoluteError (clips[i]->getPosition().getStart().inSeconds(), seconds[static_cast<size_t> (i)], 1.0e-9);
    }
};

static PlaybackTests playbackTests;
