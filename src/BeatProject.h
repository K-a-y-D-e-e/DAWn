#pragma once

#include <JuceHeader.h>
#include "DrumPattern.h"
#include "Melody.h"

/** Everything one channel needs besides its steps or notes. */
struct ChannelSettings
{
    static constexpr double minVolumeDb = -60.0, maxVolumeDb = 6.0;

    juce::File sample;          // may point to a file that is currently missing
    double volumeDb = 0.0;
    double pan = 0.0;           // -1 (left) to 1 (right)
    bool muted = false;
    bool soloed = false;
};

/** A whole beat as it is saved to disk. Plain data, for the message thread only. */
struct BeatProject
{
    static constexpr double minTempoBpm = 20.0, maxTempoBpm = 300.0;

    // One channel for each drum lane, then the one that plays the melody.
    static constexpr int melodyChannel = DrumPattern::numLanes;
    static constexpr int numChannels = melodyChannel + 1;
    static constexpr auto melodyChannelId = "bass";       // used in saved files
    static constexpr auto melodyChannelName = "808 Bass";

    static const char* getChannelName (const DrumPattern& pattern, int channel)
    {
        return channel == melodyChannel ? melodyChannelName : pattern.getLane (channel).name;
    }

    double tempoBpm = 120.0;
    DrumPattern pattern;
    Melody melody;
    std::array<ChannelSettings, numChannels> channels;
};
