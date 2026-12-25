#pragma once

#include <JuceHeader.h>
#include "Melody.h"
#include "StudioLookAndFeel.h"

/** Draws and edits the notes of a Melody.

    Left button: click an empty place to add a note, drag a note to move it, drag its
    right end to change its length. Right button: delete. The bars at the bottom set
    velocities. The selected note can also be edited with the arrow and delete keys.
*/
class PianoRollComponent  : public juce::Component
{
public:
    explicit PianoRollComponent (Melody&);
    ~PianoRollComponent() override;

    /** The length of one bar. Set it before use and when it changes. */
    void setBarLength (int ticks);

    /** Updates the display after the melody has been changed elsewhere. */
    void refresh();

    /** Moves the playback line, or hides it for -1. */
    void setPlayheadTick (int tick);

    /** Called after an edit has been written to the melody. */
    std::function<void()> onChange;

    /** Asks for a note to be heard, and for it to stop. */
    std::function<void (int note, int velocity)> onAudition;
    std::function<void()> onAuditionEnd;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Middle C is C5, as in FL Studio. */
    static juce::String getNoteName (int note)    { return juce::MidiMessage::getMidiNoteName (note, true, true, 5); }

private:
    static constexpr int keyboardWidth = 56, rowHeight = 14, velocityHeight = 46, numKeys = 128;

    class Grid;
    class VelocityLane;

    int getLoopTicks() const                      { return melody.bars * barTicks; }
    float tickToX (int tick) const;
    int xToTick (float x) const;
    int getSnapTicks() const                      { return snap.getSelectedId(); }
    void paintTimeLines (juce::Graphics&, juce::Rectangle<int>) const;
    void select (int noteIndex);
    void changed();
    void repaintNotes();

    Melody& melody;
    int barTicks = 3840;
    int selected = -1;                // an index into melody.notes
    int playheadTick = -1;

    juce::Label snapLabel, lengthLabel;
    juce::ComboBox snap, length;
    juce::Viewport viewport;
    std::unique_ptr<Grid> grid;
    std::unique_ptr<VelocityLane> velocityLane;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PianoRollComponent)
};
