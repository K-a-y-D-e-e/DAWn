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

    static constexpr int defaultStepLengthTicks = 240;   // a 1/16 note at PPQ 960
    static constexpr double straightSwingPercent = 50.0;

    struct Step
    {
        bool enabled = false;
        int velocity = defaultVelocity;   // 1..127; may be 0 only while disabled
        int microOffsetTicks = 0;
    };

    struct Lane
    {
        const char* id;     // stable identifier used in saved files
        const char* name;
        int midiNote;
        std::array<Step, numSteps> steps {};
    };

    const Lane& getLane (int lane) const                  { return lanes[index (lane)]; }
    const Step& getStep (int lane, int step) const        { return getLane (lane).steps[index (step)]; }

    int getStepLengthTicks() const                        { return stepLengthTicks; }
    int getLengthTicks() const                            { return numSteps * stepLengthTicks; }
    double getSwingPercent() const                        { return swingPercent; }

    void setStepLengthTicks (int ticks)                   { stepLengthTicks = ticks; }
    void setSwingPercent (double percent)                 { swingPercent = percent; }
    void setMidiNote (int lane, int note)                 { lanes[index (lane)].midiNote = note; }

    /** Replaces a step as it is. The caller is responsible for validating it. */
    void setStep (int lane, int step, Step value)         { mutableStep (lane, step) = value; }

    void setEnabled (int lane, int step, bool enabled)
    {
        auto& s = mutableStep (lane, step);
        s.enabled = enabled;

        if (enabled && s.velocity == 0)
            s.velocity = defaultVelocity;
    }

    void setVelocity (int lane, int step, int velocity)
    {
        mutableStep (lane, step).velocity = velocity < 1 ? 1 : (velocity > 127 ? 127 : velocity);
    }

    /** Limited to less than one step either way, as in saved files. */
    void setMicroOffsetTicks (int lane, int step, int ticks)
    {
        const int limit = stepLengthTicks - 1;
        mutableStep (lane, step).microOffsetTicks = ticks < -limit ? -limit : (ticks > limit ? limit : ticks);
    }

private:
    static std::size_t index (int i)                      { return static_cast<std::size_t> (i); }
    Step& mutableStep (int lane, int step)                { return lanes[index (lane)].steps[index (step)]; }

    std::array<Lane, numLanes> lanes
    {{
        { "kick",       "Kick",       36 },
        { "snare",      "Snare",      38 },
        { "closed_hat", "Closed Hat", 42 },
        { "open_hat",   "Open Hat",   46 }
    }};

    int stepLengthTicks = defaultStepLengthTicks;
    double swingPercent = straightSwingPercent;
};
