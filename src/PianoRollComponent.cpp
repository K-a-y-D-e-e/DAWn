#include "PianoRollComponent.h"

namespace C = Studio::Colours;
namespace M = Studio::Metrics;

namespace
{
    constexpr int resizeHandleWidth = 7;
    constexpr int minimumLength = 30;      // a 1/128 note

    // A combo box id cannot be 0, which stands for "nothing selected".
    constexpr int glideIdOffset = 100;

    int snapDown (int tick, int snap)       { return tick / snap * snap; }
    int snapNearest (int tick, int snap)    { return snapDown (juce::jmax (0, tick) + snap / 2, snap); }
}

//==============================================================================
/** The keyboard and the notes. It scrolls vertically inside the viewport. */
class PianoRollComponent::Grid  : public juce::Component
{
public:
    explicit Grid (PianoRollComponent& o)  : owner (o)
    {
        setTitle ("Piano roll notes");
        setWantsKeyboardFocus (true);
    }

    static int noteToY (int note)    { return (numKeys - 1 - note) * rowHeight; }
    static int yToNote (int y)       { return juce::jlimit (0, numKeys - 1, numKeys - 1 - y / rowHeight); }

    juce::Rectangle<float> getBounds (const MelodyNote& n) const
    {
        const float left = owner.tickToX (n.startTick);
        const float right = owner.tickToX (juce::jmin (n.getEndTick(), owner.getLoopTicks()));
        return { left, static_cast<float> (noteToY (n.note)), juce::jmax (3.0f, right - left), static_cast<float> (rowHeight) };
    }

    void paint (juce::Graphics& g) override
    {
        const auto clip = g.getClipBounds();
        const auto notesArea = getLocalBounds().withTrimmedLeft (keyboardWidth);

        for (int note = yToNote (clip.getBottom() - 1); note <= yToNote (clip.getY()); ++note)
        {
            const bool isBlack = juce::MidiMessage::isMidiNoteBlack (note);
            const juce::Rectangle<int> row (0, noteToY (note), getWidth(), rowHeight);

            g.setColour (isBlack ? C::canvas : C::panel);
            g.fillRect (row.withTrimmedLeft (keyboardWidth));
            g.setColour (isBlack ? C::canvas : C::text.withAlpha (note == pressedKey ? 0.5f : 0.85f));
            g.fillRect (row.withWidth (keyboardWidth - 2));

            // White keys have a line between them, and an octave starts at each C.
            const bool isC = note % 12 == 0;
            g.setColour (isC ? C::textMuted.withAlpha (0.5f) : C::divider);
            g.fillRect (row.withTop (row.getBottom() - 1));

            if (isC)
            {
                g.setColour (C::textOnAccent);
                g.setFont (Studio::Fonts::small());
                g.drawText (getNoteName (note), row.withWidth (keyboardWidth - 6), juce::Justification::centredRight);
            }
        }

        owner.paintTimeLines (g, notesArea);

        // The notes of the other channels, to fit these to them.
        g.setColour (C::textMuted.withAlpha (0.3f));

        for (int other = BeatProject::melodyChannel; other < BeatProject::numChannels; ++other)
            if (other != owner.channel)
                for (const auto& n : owner.pattern->getNotes (other))
                    if (n.startTick < owner.getLoopTicks())
                        g.fillRoundedRectangle (getBounds (n).reduced (0.5f), 2.0f);

        for (size_t i = 0; i < owner.getNotes().size(); ++i)
        {
            const auto& n = owner.getNotes()[i];

            if (n.startTick >= owner.getLoopTicks())
                continue;

            const auto bounds = getBounds (n).reduced (0.5f);
            const bool isSelected = static_cast<int> (i) == owner.selected;

            g.setColour (C::padBeatA.interpolatedWith (C::accent, 0.4f + 0.6f * static_cast<float> (n.velocity) / 127.0f));
            g.fillRoundedRectangle (bounds, 2.0f);
            g.setColour (isSelected ? C::text : C::divider);
            g.drawRoundedRectangle (bounds, 2.0f, isSelected ? 1.5f : 1.0f);

            if (bounds.getWidth() > 28.0f)
            {
                g.setColour (C::textOnAccent);
                g.setFont (Studio::Fonts::small());
                g.drawText (getNoteName (n.note), bounds.withTrimmedLeft (4.0f), juce::Justification::centredLeft, false);
            }
        }

        for (const auto& n : owner.getNotes())
            if (n.glideSemitones != 0 && n.startTick < owner.getLoopTicks())
                paintGlide (g, n);

        if (owner.playheadTick >= 0)
        {
            g.setColour (C::text);
            g.fillRect (owner.tickToX (owner.playheadTick), 0.0f, 1.5f, static_cast<float> (getHeight()));
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int index = findNote (e.getPosition());
        setMouseCursor (index < 0 ? juce::MouseCursor::NormalCursor
                                  : (isOnResizeHandle (index, e.x) ? juce::MouseCursor::LeftRightResizeCursor
                                                                   : juce::MouseCursor::DraggingHandCursor));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        auto& notes = owner.getNotes();
        const int index = findNote (e.getPosition());

        if (e.x < keyboardWidth)
        {
            drag = Drag::keyboard;
            pressKey (yToNote (e.y));
        }
        else if (e.mods.isPopupMenu())
        {
            drag = Drag::erase;
            erase (index);
        }
        else if (index >= 0)
        {
            owner.select (index);
            drag = isOnResizeHandle (index, e.x) ? Drag::resize : Drag::move;
            grabOffset = owner.xToTick (e.position.x) - notes[static_cast<size_t> (index)].startTick;
            lastLength = notes[static_cast<size_t> (index)].lengthTicks;
            audition();
        }
        else
        {
            MelodyNote note;
            note.startTick = juce::jmin (snapDown (owner.xToTick (e.position.x), owner.getSnapTicks()),
                                         juce::jmax (0, owner.getLoopTicks() - minimumLength));
            note.lengthTicks = juce::jmin (lastLength, owner.getLoopTicks() - note.startTick);
            note.note = yToNote (e.y);
            notes.push_back (note);
            owner.select (static_cast<int> (notes.size()) - 1);

            drag = Drag::move;
            grabOffset = owner.xToTick (e.position.x) - note.startTick;
            owner.changed();
            audition();
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const int snap = owner.getSnapTicks();
        const int tick = owner.xToTick (e.position.x);

        if (drag == Drag::keyboard)
        {
            pressKey (yToNote (e.y));
        }
        else if (drag == Drag::erase)
        {
            erase (findNote (e.getPosition()));
        }
        else if (drag != Drag::none && ! e.mouseWasClicked())
        {
            if (drag == Drag::resize)
                resizeSelected (snapNearest (tick, snap));
            else
                moveSelected (snapNearest (tick - grabOffset, snap), yToNote (e.y));
        }
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        drag = Drag::none;
        pressKey (-1);
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        auto* note = getSelected();

        if (note == nullptr)
            return false;

        const int snap = owner.getSnapTicks();
        const int code = key.getKeyCode();

        if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
        {
            erase (owner.selected);
            return true;
        }

        const int semitones = key.getModifiers().isShiftDown() ? 12 : 1;

        if (code == juce::KeyPress::upKey)            moveSelected (note->startTick, note->note + semitones);
        else if (code == juce::KeyPress::downKey)     moveSelected (note->startTick, note->note - semitones);
        else if (code == juce::KeyPress::leftKey)     moveSelected (note->startTick - snap, note->note);
        else if (code == juce::KeyPress::rightKey)    moveSelected (note->startTick + snap, note->note);
        else                                          return false;

        return true;
    }

private:
    enum class Drag { none, keyboard, move, resize, erase };

    /** A line from the note to the pitch where it ends up. */
    void paintGlide (juce::Graphics& g, const MelodyNote& n) const
    {
        const int start = n.startTick + n.glideStartTick;
        const int end = juce::jmin (n.getEndTick(), owner.getLoopTicks());

        if (start >= end)
            return;

        const auto rowCentre = [] (int note) { return static_cast<float> (noteToY (note)) + static_cast<float> (rowHeight) / 2.0f; };
        const float target = rowCentre (juce::jlimit (0, numKeys - 1, n.note + n.glideSemitones));

        juce::Path path;
        path.startNewSubPath (owner.tickToX (start), rowCentre (n.note));
        path.lineTo (owner.tickToX (juce::jmin (start + n.glideLengthTicks, end)), target);
        path.lineTo (owner.tickToX (end), target);
        g.setColour (C::text);
        g.strokePath (path, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    MelodyNote* getSelected()
    {
        return owner.selected >= 0 ? &owner.getNotes()[static_cast<size_t> (owner.selected)] : nullptr;
    }

    /** The topmost note at a position, or -1. */
    int findNote (juce::Point<int> position) const
    {
        const auto& notes = owner.getNotes();

        if (position.x >= keyboardWidth)
            for (int i = static_cast<int> (notes.size()); --i >= 0;)
                if (notes[static_cast<size_t> (i)].startTick < owner.getLoopTicks()
                     && getBounds (notes[static_cast<size_t> (i)]).contains (position.toFloat()))
                    return i;

        return -1;
    }

    bool isOnResizeHandle (int index, int x) const
    {
        // Short notes keep most of their width for moving.
        const auto bounds = getBounds (owner.getNotes()[static_cast<size_t> (index)]);
        return static_cast<float> (x) > bounds.getRight() - juce::jmin (static_cast<float> (resizeHandleWidth), bounds.getWidth() / 3.0f);
    }

    void moveSelected (int startTick, int pitch)
    {
        auto* note = getSelected();

        if (note == nullptr)
            return;

        auto moved = *note;
        moved.note = juce::jlimit (0, numKeys - 1, pitch);
        moved.startTick = juce::jlimit (0, juce::jmax (0, owner.getLoopTicks() - note->lengthTicks), startTick);
        const bool isNewPitch = moved.note != note->note;

        if (moved == *note)
            return;

        *note = moved;
        owner.changed();

        if (isNewPitch && drag == Drag::move)
            audition();
    }

    void resizeSelected (int endTick)
    {
        auto* note = getSelected();

        if (note == nullptr)
            return;

        const int shortest = juce::jmax (minimumLength, owner.getSnapTicks());
        const int newLength = juce::jmax (shortest, juce::jmin (endTick, owner.getLoopTicks()) - note->startTick);

        if (newLength != note->lengthTicks)
        {
            note->lengthTicks = lastLength = newLength;
            note->setGlide (note->glideSemitones);    // stays in the middle
            owner.changed();
        }
    }

    void erase (int index)
    {
        if (index < 0)
            return;

        owner.getNotes().erase (owner.getNotes().begin() + index);
        owner.select (-1);
        owner.changed();
    }

    void audition()
    {
        if (const auto* note = getSelected(); note != nullptr && owner.onAudition != nullptr)
            owner.onAudition (note->note, note->velocity);
    }

    /** Plays a key of the keyboard, or releases everything for -1. */
    void pressKey (int note)
    {
        if (note < 0 && owner.onAuditionEnd != nullptr)
            owner.onAuditionEnd();
        else if (note >= 0 && note != pressedKey && owner.onAudition != nullptr)
            owner.onAudition (note, 100);

        if (note != pressedKey)
        {
            pressedKey = note;
            repaint (0, 0, keyboardWidth, getHeight());
        }
    }

    PianoRollComponent& owner;
    Drag drag = Drag::none;
    int grabOffset = 0;
    int lastLength = 480;     // new notes are as long as the last one edited
    int pressedKey = -1;
};

//==============================================================================
/** One bar for each note. Notes that start together are set together, unless one is selected. */
class PianoRollComponent::VelocityLane  : public juce::Component
{
public:
    explicit VelocityLane (PianoRollComponent& o)  : owner (o)    { setTitle ("Piano roll velocities"); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (C::canvas);
        owner.paintTimeLines (g, getLocalBounds().withTrimmedLeft (keyboardWidth));

        g.setColour (C::textMuted);
        g.setFont (Studio::Fonts::small());
        g.drawText ("Velocity", 0, 0, keyboardWidth - 6, getHeight(), juce::Justification::centredRight);

        const auto draw = [&] (size_t i)
        {
            const auto& n = owner.getNotes()[i];

            if (n.startTick >= owner.getLoopTicks())
                return;

            const float height = static_cast<float> (getHeight() - 2) * static_cast<float> (n.velocity) / 127.0f;
            g.setColour (static_cast<int> (i) == owner.selected ? C::text : C::accent);
            g.fillRect (owner.tickToX (n.startTick), static_cast<float> (getHeight()) - height, 4.0f, height);
        };

        for (size_t i = 0; i < owner.getNotes().size(); ++i)
            draw (i);

        if (owner.selected >= 0)
            draw (static_cast<size_t> (owner.selected));   // on top

        g.setColour (C::divider);
        g.fillRect (0, 0, getWidth(), 1);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        // The nearest bar within reach.
        float nearest = 10.0f;
        dragTick = -1;

        for (const auto& n : owner.getNotes())
        {
            const float distance = std::abs (owner.tickToX (n.startTick) + 2.0f - e.position.x);

            if (n.startTick < owner.getLoopTicks() && distance < nearest)
            {
                nearest = distance;
                dragTick = n.startTick;
            }
        }

        if (owner.selected >= 0 && owner.getNotes()[static_cast<size_t> (owner.selected)].startTick != dragTick)
            owner.select (-1);

        mouseDrag (e);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragTick < 0)
            return;

        const int velocity = juce::jlimit (1, 127, juce::roundToInt (127.0f * (1.0f - e.position.y / static_cast<float> (getHeight()))));

        for (size_t i = 0; i < owner.getNotes().size(); ++i)
            if (owner.selected >= 0 ? static_cast<int> (i) == owner.selected
                                    : owner.getNotes()[i].startTick == dragTick)
                owner.getNotes()[i].velocity = velocity;

        owner.changed();
    }

private:
    PianoRollComponent& owner;
    int dragTick = -1;
};

//==============================================================================
PianoRollComponent::PianoRollComponent (BeatPattern& patternToEdit)
    : pattern (&patternToEdit), grid (std::make_unique<Grid> (*this)), velocityLane (std::make_unique<VelocityLane> (*this))
{
    const auto setUpLabel = [this] (juce::Label& label, const juce::String& text)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (Studio::Fonts::small());
        label.setJustificationType (juce::Justification::centredRight);
        label.setColour (juce::Label::textColourId, C::textMuted);
        addAndMakeVisible (label);
    };

    setUpLabel (glideLabel, "Glide");
    setUpLabel (snapLabel, "Snap");
    setUpLabel (lengthLabel, "Length");

    for (size_t i = 0; i < channelButtons.size(); ++i)
    {
        auto& button = channelButtons[i];
        const int buttonChannel = BeatProject::melodyChannel + static_cast<int> (i);
        const auto name = BeatProject::getChannelName (buttonChannel);
        button.setButtonText (name);
        button.setTitle ("Edit " + name);
        button.setTooltip ("Edit the notes of " + name + ". Those of the other channels stay visible in grey.");
        button.setClickingTogglesState (true);
        button.setRadioGroupId (1);
        button.setToggleState (buttonChannel == channel, juce::dontSendNotification);
        button.onClick = [this, &button, buttonChannel] { if (button.getToggleState()) setChannel (buttonChannel); };
        addAndMakeVisible (button);
    }

    glide.addItem ("None", glideIdOffset);
    glide.addSeparator();

    for (int semitones = MelodyNote::maxGlideSemitones; semitones >= -MelodyNote::maxGlideSemitones; --semitones)
        if (semitones != 0)
            glide.addItem ((semitones > 0 ? "+" : "") + juce::String (semitones), glideIdOffset + semitones);

    glide.setTitle ("Glide");
    glide.setTooltip ("Slides the selected note to another pitch, this many semitones away, halfway through the note");
    glide.onChange = [this]
    {
        if (selected < 0)
            return;

        getNotes()[static_cast<size_t> (selected)].setGlide (glide.getSelectedId() - glideIdOffset);
        changed();
    };
    addAndMakeVisible (glide);

    // The ids are ticks at PPQ 960.
    snap.addItem ("1/4", 960);
    snap.addItem ("1/8", 480);
    snap.addItem ("1/8 triplet", 320);
    snap.addItem ("1/16", 240);
    snap.addItem ("1/16 triplet", 160);
    snap.addItem ("1/32", 120);
    snap.addItem ("Off", 1);
    snap.setSelectedId (240, juce::dontSendNotification);
    snap.setTitle ("Snap");
    snap.onChange = [this] { repaintNotes(); };
    addAndMakeVisible (snap);

    for (const int bars : { 1, 2, 4, Melody::maxBars })
        length.addItem (juce::String (bars) + (bars == 1 ? " bar" : " bars"), bars);

    length.setTitle ("Length");
    length.setTooltip ("How long the beat runs before it loops. The drum pattern repeats every bar.");
    length.onChange = [this]
    {
        pattern->melody.bars = length.getSelectedId();
        select (-1);
        changed();
    };
    addAndMakeVisible (length);

    viewport.setViewedComponent (grid.get(), false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    addAndMakeVisible (*velocityLane);

    setPattern (patternToEdit);
}

PianoRollComponent::~PianoRollComponent() = default;

void PianoRollComponent::setPattern (BeatPattern& patternToEdit)
{
    pattern = &patternToEdit;
    selected = -1;
    updateGlideBox();

    // A file may have a length that is not offered here.
    const int bars = pattern->melody.bars;
    length.setSelectedId (bars, juce::dontSendNotification);

    if (length.getSelectedId() != bars)
        length.setText (juce::String (bars) + " bars", juce::dontSendNotification);

    scrollToNotes();
    repaintNotes();
}

void PianoRollComponent::setChannel (int newChannel)
{
    if (channel == newChannel)
        return;

    channel = newChannel;
    channelButtons[static_cast<size_t> (channel - BeatProject::melodyChannel)].setToggleState (true, juce::dontSendNotification);
    glide.setVisible (channel != BeatProject::pianoChannel);    // a piano cannot slide
    glideLabel.setVisible (glide.isVisible());
    select (-1);
    showUsualRange();
    scrollToNotes();

    if (onChannelChange != nullptr)
        onChannelChange();
}

void PianoRollComponent::showUsualRange()
{
    const int middle = channel == BeatProject::melodyChannel ? 40 : channel == BeatProject::pianoChannel ? 62 : 68;
    viewport.setViewPosition (0, Grid::noteToY (middle) - viewport.getHeight() / 2);
}

void PianoRollComponent::scrollToNotes()
{
    const auto& notes = getNotes();

    if (notes.empty())
        return;

    const auto [lowest, highest] = std::minmax_element (notes.begin(), notes.end(), [] (const auto& a, const auto& b) { return a.note < b.note; });
    const int top = Grid::noteToY (highest->note), bottom = Grid::noteToY (lowest->note) + rowHeight;
    const auto view = viewport.getViewArea();

    // If they do not all fit, the lowest are shown.
    if (top < view.getY() || bottom > view.getBottom())
        viewport.setViewPosition (0, juce::jmax ((top + bottom - view.getHeight()) / 2, bottom - view.getHeight()));
}

void PianoRollComponent::setPlayheadTick (int tick)
{
    if (playheadTick == tick)
        return;

    for (const int t : { playheadTick, tick })
        if (t >= 0)
            grid->repaint (juce::roundToInt (tickToX (t)) - 2, 0, 6, grid->getHeight());

    playheadTick = tick;
}

float PianoRollComponent::tickToX (int tick) const
{
    const auto width = static_cast<float> (grid->getWidth() - keyboardWidth);
    return static_cast<float> (keyboardWidth) + width * static_cast<float> (tick) / static_cast<float> (getLoopTicks());
}

int PianoRollComponent::xToTick (float x) const
{
    const auto width = static_cast<float> (juce::jmax (1, grid->getWidth() - keyboardWidth));
    const auto position = (x - static_cast<float> (keyboardWidth)) / width;
    return juce::jlimit (0, getLoopTicks() - 1, static_cast<int> (position * static_cast<float> (getLoopTicks())));
}

void PianoRollComponent::paintTimeLines (juce::Graphics& g, juce::Rectangle<int> area) const
{
    constexpr int beat = 960;
    const auto drawLines = [&] (int spacing, juce::Colour colour)
    {
        g.setColour (colour);

        for (int tick = 0; tick < getLoopTicks(); tick += spacing)
            g.fillRect (tickToX (tick), static_cast<float> (area.getY()), 1.0f, static_cast<float> (area.getHeight()));
    };

    // The snap lines are left out where they would be too dense to read.
    if (tickToX (getSnapTicks()) - tickToX (0) >= 6.0f)
        drawLines (getSnapTicks(), C::text.withAlpha (0.06f));

    drawLines (beat, C::text.withAlpha (0.12f));
    drawLines (pattern->drums.getLengthTicks(), C::textMuted.withAlpha (0.7f));
}

void PianoRollComponent::select (int noteIndex)
{
    selected = noteIndex;
    updateGlideBox();
    repaintNotes();
}

void PianoRollComponent::updateGlideBox()
{
    const auto semitones = selected >= 0 ? getNotes()[static_cast<size_t> (selected)].glideSemitones : 0;
    glide.setSelectedId (glideIdOffset + semitones, juce::dontSendNotification);
    glide.setEnabled (selected >= 0);
}

void PianoRollComponent::changed()
{
    repaintNotes();

    if (onChange != nullptr)
        onChange();
}

void PianoRollComponent::repaintNotes()
{
    grid->repaint();
    velocityLane->repaint();
}

void PianoRollComponent::paint (juce::Graphics& g)
{
    Studio::drawPanel (g, getLocalBounds(), "PIANO ROLL");

    g.setColour (C::textMuted);
    g.setFont (Studio::Fonts::small());
    g.drawText ("Click to add a note, drag to move it, drag its end to resize, right-click to delete",
                getLocalBounds().removeFromTop (M::panelHeaderHeight).withLeft (channelButtons.back().getRight() + M::padding).withRight (glideLabel.getX()),
                juce::Justification::centredLeft, true);
}

void PianoRollComponent::resized()
{
    auto area = getLocalBounds();
    auto header = area.removeFromTop (M::panelHeaderHeight).reduced (M::padding, 4);

    length.setBounds (header.removeFromRight (90));
    lengthLabel.setBounds (header.removeFromRight (50));
    snap.setBounds (header.removeFromRight (110));
    snapLabel.setBounds (header.removeFromRight (44));
    glide.setBounds (header.removeFromRight (76));
    glideLabel.setBounds (header.removeFromRight (44));

    header.removeFromLeft (90);

    for (auto& button : channelButtons)
    {
        button.setBounds (header.removeFromLeft (76));
        header.removeFromLeft (2);
    }

    velocityLane->setBounds (area.removeFromBottom (velocityHeight).withTrimmedRight (viewport.getScrollBarThickness()));

    const bool isFirstLayout = viewport.getHeight() == 0;
    viewport.setBounds (area);
    grid->setSize (area.getWidth() - viewport.getScrollBarThickness(), numKeys * rowHeight);

    if (isFirstLayout)
    {
        showUsualRange();
        scrollToNotes();
    }
}
