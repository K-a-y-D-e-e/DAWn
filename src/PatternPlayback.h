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

    /** Channel mixer controls, applied to the lane's Tracktion track. They stay
        in place across apply() and are not part of the pattern file.
    */
    void setLaneVolumeDb (int lane, float decibels);
    void setLanePan (int lane, float pan);              // -1 (left) to 1 (right)
    void setLaneMuted (int lane, bool muted);
    void setLaneSoloed (int lane, bool soloed);

    /** The step a lane is on at the transport position, including swing and micro
        offsets, or -1 before the first step. It follows the applied pattern, or
        the given one if nothing has been applied. For display only.
    */
    int getPlayingStep (const DrumPattern& current, int lane) const;

private:
    void removeGeneratedClips();
    tracktion::AudioTrack* getTrack (int lane) const;

    tracktion::Edit& edit;
    std::array<juce::File, DrumPattern::numLanes> samples;
    std::optional<DrumPattern> applied;
};
