#pragma once

#include <JuceHeader.h>
#include "LevelReading.h"
#include "Sequence.h"

/** Turns the drum hits of a Sequence into audio clips in a Tracktion Edit, one track per
    lane, and its notes into a MIDI clip on a further track. Channels are numbered as in BeatProject.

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

    /** Turned off while a plugin plays the melody. */
    void setBuiltInInstrumentEnabled (bool);

    juce::File getSample (int channel) const              { return samples[static_cast<size_t> (channel)]; }

    struct UpdateResult
    {
        juce::String message;    // empty if there is nothing to report
        bool isError = false;
    };

    /** Makes the clips match the sequence, samples and tempo, and loops the transport over
        the sequence's length. Only clips that differ are touched, so this can be called
        after every edit, including during playback.
    */
    UpdateResult update (const Sequence&);

    /** Channel mixer controls, applied to the channel's Tracktion track. They take
        effect at once and need no update().
    */
    void setVolumeDb (int channel, float decibels);
    void setPan (int channel, float pan);              // -1 (left) to 1 (right)
    void setMuted (int channel, bool muted);
    void setSoloed (int channel, bool soloed);

    /** Applied after all channels, in playback and in exports. */
    void setMasterVolumeDb (float decibels);

    /** The highest levels since the last call: a channel's after its volume and pan, and
        the master's after the master volume. For display only.
    */
    LevelReading getChannelLevel (int channel);
    LevelReading getMasterLevel();

    /** Sounds a melody note until stopAudition(), without changing the Edit. */
    void audition (int note, int velocity);
    void stopAudition();

    /** The transport position in a loop of the given length. For display only. */
    int getPlayingTick (int loopTicks) const;

private:
    bool isReadable (const juce::File&) const;
    tracktion::AudioTrack* getTrack (int channel) const;
    void createMelodyInstrument();
    void updateMelodyClip (const std::vector<MelodyNote>&, tracktion::TimePosition loopEnd);

    /** Reads a Tracktion level measurer, which may be replaced or deleted at any time. */
    class LevelReader
    {
    public:
        ~LevelReader()    { connect (nullptr); }

        LevelReading read (tracktion::LevelMeasurer*);

    private:
        void connect (tracktion::LevelMeasurer*);

        juce::WeakReference<tracktion::LevelMeasurer> measurer;
        tracktion::LevelMeasurer::Client client;
    };

    tracktion::Edit& edit;
    std::array<LevelReader, BeatProject::numChannels> channelLevels;
    LevelReader masterLevel;
    std::array<juce::File, BeatProject::numChannels> samples;

    struct HitClip
    {
        int tick = 0;
        tracktion::WaveAudioClip::Ptr clip;
    };

    void updateHitClips (int lane, const std::vector<Sequence::Hit>&, double sampleLength, juce::StringArray& unreadableSamples);

    std::array<std::vector<HitClip>, DrumPattern::numLanes> hitClips;    // in order

    tracktion::MidiClip::Ptr melodyClip;
    std::vector<MelodyNote> melodyClipNotes;            // what the clip holds
    tracktion::Plugin::Ptr melodyInstrument;
    bool usesBuiltInInstrument = true;
};
