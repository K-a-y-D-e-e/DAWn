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
    std::optional<PluginState> instrument {};   // plays the notes instead of the sample; melody channel only
};

/** A named pattern: what the Channel Rack and Piano Roll edit, and the playlist arranges. */
struct BeatPattern
{
    juce::String name { "Pattern 1" };
    DrumPattern drums;
    Melody melody;

    /** One loop: the melody's length, with the drums repeated underneath. */
    int getLengthTicks() const    { return melody.bars * drums.getLengthTicks(); }

    bool isEmpty() const
    {
        for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
            for (const auto& step : drums.getLane (lane).steps)
                if (step.enabled)
                    return false;

        return melody.notes.empty();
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

    // One channel for each drum lane, then the one that plays the melody.
    static constexpr int melodyChannel = DrumPattern::numLanes;
    static constexpr int numChannels = melodyChannel + 1;
    static constexpr auto melodyChannelId = "bass";       // used in saved files
    static constexpr auto melodyChannelName = "808 Bass";

    static constexpr int maxPatterns = 99;

    static juce::String getChannelName (int channel)
    {
        return channel == melodyChannel ? melodyChannelName : DrumPattern().getLane (channel).name;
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
