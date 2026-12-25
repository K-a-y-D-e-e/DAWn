#pragma once

#include "DrumPattern.h"

/** What the co-producer found in a reference track. It has none of the track's audio or melody. */
struct ReferenceAnalysis
{
    double tempoBpm = 120.0;
    bool isTempoSteady = true;
    juce::StringArray keys;       // the likeliest first, such as "F# minor"
    juce::StringArray chords;     // in order, such as "F#m"
    DrumPattern groove;           // the typical bar

    /** The chords until they repeat, or the first few if they do not. */
    juce::StringArray getChordLoop() const
    {
        constexpr int longest = 8;

        for (int length = 1; length <= longest && 2 * length <= chords.size(); ++length)
        {
            bool repeats = true;

            for (int i = 0; i < length; ++i)
                repeats = repeats && chords[i] == chords[i + length];

            if (repeats)
                return juce::StringArray (chords.begin(), length);
        }

        return juce::StringArray (chords.begin(), juce::jmin (longest, chords.size()));
    }

    /** For the description of a beat. */
    juce::String toDescription() const
    {
        auto text = juce::String (tempoBpm, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " BPM, " + keys[0];

        if (! chords.isEmpty())
            text << ", chords " << getChordLoop().joinIntoString (" ");

        return text;
    }
};
