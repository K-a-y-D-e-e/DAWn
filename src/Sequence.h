#pragma once

#include "BeatProject.h"

/** What to play, on one timeline: a pattern, or a whole song made of patterns. Positions
    are in ticks at PPQ 960. Plain data, for the message thread only.
*/
struct Sequence
{
    struct Hit
    {
        int tick = 0;
        int velocity = 0;    // 1..127
    };

    /** In order for each drum lane, with no two at the same tick. */
    std::array<std::vector<Hit>, DrumPattern::numLanes> hits;

    /** In order. Notes of the same pitch do not overlap, because MIDI cannot hold a key down twice. */
    std::vector<MelodyNote> notes, piano, lead;

    /** The notes of a channel for which BeatProject::playsNotes() is true. */
    std::vector<MelodyNote>& getNotes (int channel)                { return channel == BeatProject::pianoChannel ? piano : channel == BeatProject::leadChannel ? lead : notes; }
    const std::vector<MelodyNote>& getNotes (int channel) const    { return channel == BeatProject::pianoChannel ? piano : channel == BeatProject::leadChannel ? lead : notes; }

    int lengthTicks = 0;

    /** The pattern's loop, played a number of times. */
    static Sequence fromPattern (const BeatPattern&, int repeats = 1);

    /** The playlist from its start to the end of its last clip. */
    static Sequence fromSong (const BeatProject&);
};

/** The last step of a lane that starts at or before a tick within the pattern, including
    swing and micro offsets, or -1 before the first one.
*/
int getStepAtTick (const DrumPattern&, int lane, int tick);
