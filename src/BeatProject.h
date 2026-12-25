#pragma once

#include <JuceHeader.h>
#include "DrumPattern.h"

/** Everything one lane needs besides its steps. */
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

    double tempoBpm = 120.0;
    DrumPattern pattern;
    std::array<ChannelSettings, DrumPattern::numLanes> channels;
};
