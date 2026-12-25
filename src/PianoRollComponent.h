#pragma once

#include <JuceHeader.h>
#include "BeatProject.h"
#include "StudioLookAndFeel.h"

/** Draws and edits the notes of a pattern, for one channel at a time.

    Left button: click an empty place to add a note, drag a note to move it, drag its
    right end to change its length. Right button: delete. The bars at the bottom set
    velocities. The selected note can also be edited with the arrow and delete keys, and
    given a glide to another pitch.
*/
class PianoRollComponent  : public juce::Component
{
public:
    explicit PianoRollComponent (BeatPattern&);
    ~PianoRollComponent() override;

    /** Edits another pattern from now on. It must outlive its use here. */
    void setPattern (BeatPattern&);

    /** Edits the notes of another channel, for which BeatProject::playsNotes() is true. */
    void setChannel (int newChannel);
    int getChannel() const                        { return channel; }

    /** Moves the playback line, or hides it for -1. */
    void setPlayheadTick (int tick);

    /** Called after an edit has been written to the notes. */
    std::function<void()> onChange;

    /** Called after setChannel(), or the buttons, have chosen another channel. */
    std::function<void()> onChannelChange;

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

    int getLoopTicks() const                      { return pattern->getLengthTicks(); }
    std::vector<MelodyNote>& getNotes()           { return pattern->getNotes (channel); }
    float tickToX (int tick) const;
    int xToTick (float x) const;
    int getSnapTicks() const                      { return snap.getSelectedId(); }
    void paintTimeLines (juce::Graphics&, juce::Rectangle<int>) const;
    void select (int noteIndex);
    void updateGlideBox();
    void showUsualRange();
    void scrollToNotes();    // if some are out of view
    void changed();
    void repaintNotes();

    BeatPattern* pattern;
    int channel = BeatProject::melodyChannel;
    int selected = -1;                // an index into the notes
    int playheadTick = -1;

    std::array<juce::TextButton, BeatProject::numChannels - BeatProject::melodyChannel> channelButtons;
    juce::Label glideLabel, snapLabel, lengthLabel;
    juce::ComboBox glide, snap, length;
    juce::Viewport viewport;
    std::unique_ptr<Grid> grid;
    std::unique_ptr<VelocityLane> velocityLane;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PianoRollComponent)
};
