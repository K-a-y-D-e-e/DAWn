#include "TestHelpers.h"
#include "MixerComponent.h"
#include "PatternPlayback.h"

class MixerTests  : public juce::UnitTest
{
public:
    MixerTests()  : juce::UnitTest ("Mixer", "AIDrivenDAW") {}

    void runTest() override
    {
        beginTest ("Meters show the level after volume, pan, mute, solo and master volume");
        {
            const TestHelpers::TemporaryFolder temp;
            TestHelpers::TestEngine host;
            TestHelpers::OfflineDevice device (host.engine);
            PatternPlayback playback (*host.edit);

            BeatPattern pattern;

            for (int channel : { 0, 1 })
            {
                playback.setSample (channel, TestHelpers::writeSample (temp.folder.getChildFile (juce::String (channel) + ".wav"), 0.5f, 3.0));
                pattern.drums.setStep (channel, 0, { true, 127, 0 });
            }

            playback.setMasterVolumeDb (-10.0f);
            playback.setVolumeDb (0, -6.0f);
            playback.setPan (1, 1.0f);
            playback.update (Sequence::fromPattern (pattern));
            expectLessThan (playback.getMasterLevel().leftDb, -90.0f);

            device.play (0.2);
            host.edit->getTransport().play (false);
            device.play (0.2);

            // Reads what has happened since the last call, so the changes below start from a clean slate.
            const auto readAll = [&]
            {
                device.play (0.2);
                playback.getChannelLevel (0);
                playback.getChannelLevel (1);
                playback.getMasterLevel();
                device.play (0.1);
                return std::array { playback.getChannelLevel (0), playback.getChannelLevel (1), playback.getMasterLevel() };
            };

            auto levels = readAll();
            const float half = juce::Decibels::gainToDecibels (0.5f);
            expectWithinAbsoluteError (levels[0].leftDb, half - 6.0f, 0.1f);
            expectWithinAbsoluteError (levels[0].rightDb, half - 6.0f, 0.1f);
            expectLessThan (levels[1].leftDb, -60.0f);
            expectGreaterThan (levels[1].rightDb, half - 0.1f);
            expectWithinAbsoluteError (levels[2].leftDb, half - 16.0f, 0.1f);

            playback.setMuted (0, true);
            levels = readAll();
            expectLessThan (levels[2].leftDb, -60.0f);

            playback.setMuted (0, false);
            playback.setSoloed (0, true);
            levels = readAll();
            expectWithinAbsoluteError (levels[2].leftDb, half - 16.0f, 0.1f);
            expectWithinAbsoluteError (levels[2].rightDb, half - 16.0f, 0.1f);
            host.edit->getTransport().stop (false, false);
        }

        beginTest ("The controls report changes by the user, and not those made for them");
        {
            MixerControls controls ("Kick", juce::Slider::LinearVertical);
            int numChanges = 0;
            controls.onChange = [&numChanges] { ++numChanges; };

            ChannelSettings settings;
            settings.sample = juce::File::getCurrentWorkingDirectory().getChildFile ("kick.wav");
            settings.volumeDb = -7.5;
            settings.pan = 0.25;
            settings.soloed = true;
            controls.setValues (settings);
            expectEquals (numChanges, 0);

            controls.volume.setValue (-3.0, juce::sendNotificationSync);
            expectEquals (numChanges, 1);

            auto changed = settings;
            controls.writeTo (changed);
            expectEquals (changed.volumeDb, -3.0);
            expectEquals (changed.pan, 0.25);
            expect (changed.soloed && ! changed.muted && changed.sample == settings.sample);
        }

        beginTest ("The clip light stays on until it is clicked");
        {
            LevelMeterComponent meter;
            meter.setLevel ({ -1.0f, -1.0f });
            expect (! meter.hasClipped());
            meter.setLevel ({ -1.0f, 0.5f });
            meter.setLevel ({});
            expect (meter.hasClipped());
        }
    }
};

static MixerTests mixerTests;
