#pragma once

#include <algorithm>
#include <vector>

/** One note of a Melody. Positions are in ticks at PPQ 960, from the start of the loop. */
struct MelodyNote
{
    int startTick = 0;
    int lengthTicks = 240;
    int note = 36;            // MIDI note number
    int velocity = 100;       // 1..127

    // A glide: from this many ticks into the note, the pitch slides by some semitones and
    // stays there. None for 0 semitones.
    static constexpr int maxGlideSemitones = 12;
    int glideSemitones = 0;
    int glideStartTick = 0;
    int glideLengthTicks = 0;

    int getEndTick() const    { return startTick + lengthTicks; }

    /** Adds a glide halfway through the note, lasting a 1/16 at most, or removes it for 0. */
    void setGlide (int semitones)
    {
        glideSemitones = std::clamp (semitones, -maxGlideSemitones, maxGlideSemitones);
        glideStartTick = glideSemitones != 0 ? lengthTicks / 2 : 0;
        glideLengthTicks = glideSemitones != 0 ? std::min (240, lengthTicks / 2) : 0;
    }

    bool operator== (const MelodyNote&) const = default;
};

/** The notes of the piano roll. Plain data, for the message thread only.

    The beat loops over the melody, and the drum pattern repeats underneath it. Notes
    beyond the end are kept but not played, so shortening the loop loses nothing.
*/
struct Melody
{
    static constexpr int maxBars = 8;

    int bars = 1;    // the number of times the drum pattern plays in one loop
    std::vector<MelodyNote> notes;

    bool operator== (const Melody&) const = default;
};
