#pragma once

#include <JuceHeader.h>
#include "BeatProject.h"
#include "StudioLookAndFeel.h"

/** Arranges patterns into a song.

    Left button: click an empty place to add the current pattern, drag a clip to move it,
    double-click it to edit its pattern. Right button: delete. The selected clip can also
    be moved and deleted with the arrow and delete keys. A click on the bar numbers sets
    where playback starts.
*/
class PlaylistComponent  : public juce::Component
{
public:
    explicit PlaylistComponent (BeatProject&);
    ~PlaylistComponent() override;

    /** The pattern that a click adds. */
    void setCurrentPattern (int index);

    /** Updates the display after patterns or clips have been changed elsewhere. */
    void refresh();

    /** Moves the playback line, or hides it for -1. */
    void setPlayheadTick (int tick);

    int getStartBar() const                       { return startBar; }
    void setStartBar (int bar);

    /** Called after an edit has been written to the project's playlist. */
    std::function<void()> onChange;

    std::function<void (int pattern)> onOpenPattern;
    std::function<void()> onStartBarChange;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    static constexpr int rulerHeight = 20, trackHeight = 34, labelWidth = 30;

    class Grid;

    float tickToX (int tick) const;
    void updateGridSize();
    void changed();

    BeatProject& project;
    int currentPattern = 0;
    int selected = -1;                // an index into the project's playlist
    int startBar = 0;
    int playheadTick = -1;

    juce::Label zoomLabel;
    juce::Slider zoom;                // the width of a bar in pixels
    juce::Viewport viewport;
    std::unique_ptr<Grid> grid;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlaylistComponent)
};
