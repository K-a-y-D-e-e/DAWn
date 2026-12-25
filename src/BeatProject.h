#pragma once

#include <JuceHeader.h>
#include "DrumPattern.h"
#include "Melody.h"

/** A VST3 plugin and its settings, as saved in a project. */
struct PluginState
{
    static constexpr int maxEffects = 8;    // for each channel, and for the master

    juce::PluginDescription description;
    juce::String state;                     // what the plugin saved, in JUCE's base 64 format; empty for its defaults
    bool bypassed = false;
};

/** Everything one channel needs besides its steps or notes. */
struct ChannelSettings
{
    static constexpr double minVolumeDb = -60.0, maxVolumeDb = 6.0;

    juce::File sample;          // may point to a file that is currently missing
    double volumeDb = 0.0;
    double pan = 0.0;           // -1 (left) to 1 (right)
    bool muted = false;
    bool soloed = false;
    std::vector<PluginState> effects {};        // in the order that the sound passes through them
    std::optional<PluginState> instrument {};   // plays the notes instead of the sample; only for channels that play notes
};

/** A named pattern: what the Channel Rack and Piano Roll edit, and the playlist arranges. */
struct BeatPattern
{
    juce::String name { "Pattern 1" };
    DrumPattern drums;
    Melody melody;                      // the bass, and the length of the loop
    std::vector<MelodyNote> piano {}, lead {};    // over the same loop

    /** One loop: the melody's length, with the drums repeated underneath. */
    int getLengthTicks() const    { return melody.bars * drums.getLengthTicks(); }

    /** The notes of a channel for which BeatProject::playsNotes() is true. */
    std::vector<MelodyNote>& getNotes (int channel);
    const std::vector<MelodyNote>& getNotes (int channel) const;

    bool isEmpty() const
    {
        for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
            for (const auto& step : drums.getLane (lane).steps)
                if (step.enabled)
                    return false;

        return melody.notes.empty() && piano.empty() && lead.empty();
    }
};

/** One placement of a pattern in the song. It refers to the pattern, so edits to the
    pattern are heard wherever it is placed.
*/
struct PlaylistClip
{
    static constexpr int ticksPerBar = 3840;                // 4/4 at PPQ 960
    static constexpr int numTracks = 8, maxBars = 256;      // the size of the playlist

    int pattern = 0;     // an index into BeatProject::patterns
    int track = 0;       // for a tidy layout only; every track plays
    int startBar = 0;

    bool operator== (const PlaylistClip&) const = default;
};

/** A whole song as it is saved to disk. Plain data, for the message thread only. */
struct BeatProject
{
    static constexpr double minTempoBpm = 20.0, maxTempoBpm = 300.0;

    // One channel for each drum lane, then the ones that play notes.
    static constexpr int melodyChannel = DrumPattern::numLanes;
    static constexpr int pianoChannel = melodyChannel + 1;
    static constexpr int leadChannel = pianoChannel + 1;
    static constexpr int numChannels = leadChannel + 1;

    static constexpr bool playsNotes (int channel)    { return channel >= melodyChannel && channel < numChannels; }

    static constexpr int maxPatterns = 99;

    static juce::String getChannelName (int channel)
    {
        return channel == melodyChannel ? "808 Bass" : channel == pianoChannel ? "Piano" : channel == leadChannel ? "Melody" : DrumPattern().getLane (channel).name;
    }

    /** As used in saved files, where "melody" has always meant the bass. */
    static juce::String getChannelId (int channel)
    {
        return channel == melodyChannel ? "bass" : channel == pianoChannel ? "piano" : channel == leadChannel ? "lead" : DrumPattern().getLane (channel).id;
    }

    /** Also removes its clips. The last pattern cannot be removed. */
    void removePattern (int index)
    {
        if (patterns.size() < 2)
            return;

        patterns.erase (patterns.begin() + index);
        std::erase_if (playlist, [index] (const auto& clip) { return clip.pattern == index; });

        for (auto& clip : playlist)
            if (clip.pattern > index)
                --clip.pattern;
    }

    static constexpr double defaultMasterVolumeDb = -3.0;    // leaves some headroom

    double tempoBpm = 120.0;
    double masterVolumeDb = defaultMasterVolumeDb;
    std::vector<PluginState> masterEffects;
    std::vector<BeatPattern> patterns { BeatPattern() };    // never empty
    std::vector<PlaylistClip> playlist;
    std::array<ChannelSettings, numChannels> channels;
};

inline std::vector<MelodyNote>& BeatPattern::getNotes (int channel)
{
    jassert (BeatProject::playsNotes (channel));
    return channel == BeatProject::pianoChannel ? piano : channel == BeatProject::leadChannel ? lead : melody.notes;
}

inline const std::vector<MelodyNote>& BeatPattern::getNotes (int channel) const
{
    return const_cast<BeatPattern*> (this)->getNotes (channel);
}
