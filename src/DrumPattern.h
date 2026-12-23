#pragma once

#include <array>
#include <cstddef>

/** A 16-step, four-lane drum pattern. Plain data with no UI or engine dependencies.

    Fixed-size storage, so it never allocates. It is not synchronised: use it
    from the message thread only until playback defines a hand-over to audio.
*/
class DrumPattern
{
public:
    static constexpr int numSteps = 16;
    static constexpr int numLanes = 4;
    static constexpr int defaultVelocity = 100;

    struct Step
    {
        bool enabled = false;
        int velocity = defaultVelocity;   // MIDI velocity, 1..127
    };

    struct Lane
    {
        const char* name;
        int midiNote;
        std::array<Step, numSteps> steps {};
    };

    const Lane& getLane (int lane) const                  { return lanes[index (lane)]; }
    const Step& getStep (int lane, int step) const        { return getLane (lane).steps[index (step)]; }

    void setEnabled (int lane, int step, bool enabled)    { mutableStep (lane, step).enabled = enabled; }

    void setVelocity (int lane, int step, int velocity)
    {
        mutableStep (lane, step).velocity = velocity < 1 ? 1 : (velocity > 127 ? 127 : velocity);
    }

private:
    static std::size_t index (int i)                      { return static_cast<std::size_t> (i); }
    Step& mutableStep (int lane, int step)                { return lanes[index (lane)].steps[index (step)]; }

    std::array<Lane, numLanes> lanes
    {{
        { "Kick",       36 },
        { "Snare",      38 },
        { "Closed Hat", 42 },
        { "Open Hat",   46 }
    }};
};
