#pragma once

#include <JuceHeader.h>
#include "DrumPattern.h"

/** Turns a DrumPattern into audio clips in a Tracktion Edit, one track per lane.

    Everything here reads files or changes the Edit, so call it from the message
    thread only. Tracktion schedules the resulting clips on the audio thread.
*/
class PatternPlayback
{
public:
    static constexpr int ticksPerQuarterNote = 960;

    explicit PatternPlayback (tracktion::Edit&);

    /** Assigns a WAV file to a lane. On failure the previous sample is kept. */
    juce::Result setSample (int lane, const juce::File&);

    juce::File getSample (int lane) const                 { return samples[static_cast<size_t> (lane)]; }

    struct ApplyResult
    {
        juce::String message;
        bool isError = false;
    };

    /** Replaces the previously generated clips with clips for this pattern, and
        loops the transport over one pattern length.
    */
    ApplyResult apply (const DrumPattern&);

private:
    void removeGeneratedClips();

    tracktion::Edit& edit;
    std::array<juce::File, DrumPattern::numLanes> samples;
};
