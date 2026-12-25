#pragma once

#include "BeatProject.h"

/** A beat from the co-producer: what it adds to a project, and how to describe it. */
struct GeneratedBeat
{
    juce::String name, key;                 // the key as text, such as "F# minor"
    double tempoBpm = 120.0;
    bool hasModelDrums = false;             // from the trained drum model, and not from genre rules
    std::vector<BeatPattern> patterns;      // never empty once loaded
    std::vector<PlaylistClip> playlist;     // refers to these patterns

    /** Replaces the patterns, playlist and tempo. Samples, plugins and the mixer stay. */
    void replaceIn (BeatProject&) const;

    /** Adds the patterns, and places the arrangement after the end of the song. The tempo stays.
        Fails without changing anything if there is no room.
    */
    juce::Result addTo (BeatProject&) const;
};
