#pragma once

#include <JuceHeader.h>
#include "BeatProject.h"

/** Turns a DrumPattern into audio clips in a Tracktion Edit, one track per lane, and a
    Melody into a MIDI clip on a further track. Channels are numbered as in BeatProject.

    Everything here reads files or changes the Edit, so call it from the message
    thread only. Tracktion schedules the resulting clips on the audio thread.
*/
class PatternPlayback
{
public:
    static constexpr int ticksPerQuarterNote = 960;

    /** The melody channel's sample plays at its own pitch on this MIDI note. */
    static constexpr int sampleRootNote = 36;

    explicit PatternPlayback (tracktion::Edit&);

    /** Assigns a WAV file to a channel. On failure the previous sample is kept.
        Without a sample, a drum channel is silent and the melody plays a sine bass.
    */
    juce::Result setSample (int channel, const juce::File&);

    /** Assigns whatever a saved project refers to, or nothing for an empty File. A file
        that cannot be read stays assigned, so that saving the project again keeps it.
        Returns false in that case.
    */
    bool restoreSample (int channel, const juce::File&);

    juce::File getSample (int channel) const              { return samples[static_cast<size_t> (channel)]; }

    struct UpdateResult
    {
        juce::String message;    // empty if there is nothing to report
        bool isError = false;
    };

    /** Makes the clips match the pattern, melody, samples and tempo, and loops the
        transport over the melody's length, repeating the pattern as often as needed. Only clips that differ are touched, so this can be
        called after every edit, including during playback.
    */
    UpdateResult update (const DrumPattern&, const Melody&);

    /** Channel mixer controls, applied to the channel's Tracktion track. They take
        effect at once and need no update().
    */
    void setVolumeDb (int channel, float decibels);
    void setPan (int channel, float pan);              // -1 (left) to 1 (right)
    void setMuted (int channel, bool muted);
    void setSoloed (int channel, bool soloed);

    /** Sounds a melody note until stopAudition(), without changing the Edit. */
    void audition (int note, int velocity);
    void stopAudition();

    /** The transport position in the loop. For display only. */
    int getPlayingTick (const DrumPattern&, const Melody&) const;

    /** The step a lane is on at the transport position, including swing and micro
        offsets, or -1 before the first step. For display only.
    */
    int getPlayingStep (const DrumPattern&, int lane) const;

private:
    bool isReadable (const juce::File&) const;
    tracktion::AudioTrack* getTrack (int channel) const;
    void createMelodyInstrument();
    void updateMelodyClip (std::vector<MelodyNote>, tracktion::TimePosition loopEnd);

    tracktion::Edit& edit;
    std::array<juce::File, BeatProject::numChannels> samples;

    using PatternClips = std::array<std::array<tracktion::WaveAudioClip::Ptr, DrumPattern::numSteps>, DrumPattern::numLanes>;
    std::array<PatternClips, Melody::maxBars> clips;    // one set for each time the pattern plays

    tracktion::MidiClip::Ptr melodyClip;
    std::vector<MelodyNote> melodyClipNotes;            // what the clip holds
    tracktion::Plugin::Ptr melodyInstrument;
};
