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
    }
};

static PlaybackTests playbackTests;
