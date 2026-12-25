#include "Sequence.h"

namespace
{
    /** The tick at which a step sounds, including swing and its micro offset.

        Swing is the position of each off-beat step within its pair of steps:
        50% is straight, 75% delays it by half a step.
    */
    int getStepTick (const DrumPattern& pattern, int lane, int step)
    {
        const int length = pattern.getStepLengthTicks();
        int tick = step * length + pattern.getStep (lane, step).microOffsetTicks;

        if (step % 2 != 0)
            tick += juce::roundToInt ((pattern.getSwingPercent() - 50.0) / 50.0 * length);

        // Nothing can start before the pattern does.
        return juce::jmax (0, tick);
    }

    void addPattern (Sequence& sequence, const BeatPattern& pattern, int startTick)
    {
        const int loopTicks = pattern.getLengthTicks();

        for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
            for (int bar = 0; bar < pattern.melody.bars; ++bar)
                for (int step = 0; step < DrumPattern::numSteps; ++step)
                    if (const auto& s = pattern.drums.getStep (lane, step); s.enabled)
                        sequence.hits[static_cast<size_t> (lane)].push_back (
                            { startTick + bar * pattern.drums.getLengthTicks() + getStepTick (pattern.drums, lane, step), s.velocity });

        for (int channel = BeatProject::melodyChannel; channel < BeatProject::numChannels; ++channel)
        {
            for (auto note : pattern.getNotes (channel))
            {
                if (note.startTick >= loopTicks)
                    continue;

                note.lengthTicks = juce::jmin (note.lengthTicks, loopTicks - note.startTick);
                note.startTick += startTick;
                sequence.getNotes (channel).push_back (note);
            }
        }

        sequence.lengthTicks = juce::jmax (sequence.lengthTicks, startTick + loopTicks);
    }

    void tidy (std::vector<MelodyNote>& notes)
    {
        // By pitch first, so that notes that could overlap are neighbours. The longest of the notes at one tick is kept.
        std::stable_sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b)
        {
            if (a.note != b.note)            return a.note < b.note;
            if (a.startTick != b.startTick)  return a.startTick < b.startTick;
            return a.lengthTicks > b.lengthTicks;
        });

        notes.erase (std::unique (notes.begin(), notes.end(), [] (const auto& a, const auto& b)
        {
            return a.note == b.note && a.startTick == b.startTick;
        }), notes.end());

        for (size_t i = 1; i < notes.size(); ++i)
            if (notes[i].note == notes[i - 1].note)
                notes[i - 1].lengthTicks = juce::jmin (notes[i - 1].lengthTicks, notes[i].startTick - notes[i - 1].startTick);

        std::stable_sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b) { return a.startTick < b.startTick; });
    }

    /** Sorts everything, and resolves what sounds twice at once. */
    void tidy (Sequence& sequence)
    {
        for (auto& hits : sequence.hits)
        {
            // The loudest of the hits at one tick comes first, and is kept.
            std::sort (hits.begin(), hits.end(), [] (const auto& a, const auto& b)
            {
                return a.tick != b.tick ? a.tick < b.tick : a.velocity > b.velocity;
            });

            hits.erase (std::unique (hits.begin(), hits.end(), [] (const auto& a, const auto& b) { return a.tick == b.tick; }), hits.end());
        }

        for (int channel = BeatProject::melodyChannel; channel < BeatProject::numChannels; ++channel)
            tidy (sequence.getNotes (channel));
    }
}

Sequence Sequence::fromPattern (const BeatPattern& pattern, int repeats)
{
    Sequence sequence;

    for (int i = 0; i < repeats; ++i)
        addPattern (sequence, pattern, i * pattern.getLengthTicks());

    tidy (sequence);
    return sequence;
}

Sequence Sequence::fromSong (const BeatProject& project)
{
    Sequence sequence;

    for (const auto& clip : project.playlist)
        addPattern (sequence, project.patterns[static_cast<size_t> (clip.pattern)], clip.startBar * PlaylistClip::ticksPerBar);

    tidy (sequence);
    return sequence;
}

int getStepAtTick (const DrumPattern& pattern, int lane, int tick)
{
    int playing = -1;

    for (int step = 0; step < DrumPattern::numSteps; ++step)
        if (getStepTick (pattern, lane, step) <= tick)
            playing = step;

    return playing;
}
