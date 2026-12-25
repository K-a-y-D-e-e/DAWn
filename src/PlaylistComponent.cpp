#include "PlaylistComponent.h"
#include "Sequence.h"

namespace C = Studio::Colours;
namespace M = Studio::Metrics;

class PlaylistComponent::Grid  : public juce::Component
{
public:
    explicit Grid (PlaylistComponent& o)  : owner (o)
    {
        setWantsKeyboardFocus (true);
        setTitle ("Playlist");
    }

    void paint (juce::Graphics& g) override
    {
        const auto visible = owner.viewport.getViewArea();
        const float barWidth = owner.tickToX (PlaylistClip::ticksPerBar) - owner.tickToX (0);
        const int firstBar = juce::jmax (0, static_cast<int> (static_cast<float> (visible.getX() - labelWidth) / barWidth));
        const int lastBar = juce::jmin (PlaylistClip::maxBars, static_cast<int> (static_cast<float> (visible.getRight()) / barWidth) + 1);

        for (int track = 0; track < PlaylistClip::numTracks; ++track)
        {
            const juce::Rectangle<int> row (visible.getX(), getTrackY (track), visible.getWidth(), trackHeight);
            g.setColour (track % 2 == 0 ? C::padBeatB : C::canvas);
            g.fillRect (row);
            g.setColour (C::divider);
            g.fillRect (row.withTop (row.getBottom() - 1));
        }

        for (int bar = firstBar; bar <= lastBar; ++bar)
        {
            g.setColour (bar % 4 == 0 ? C::textMuted.withAlpha (0.5f) : C::text.withAlpha (0.08f));
            g.fillRect (owner.tickToX (bar * PlaylistClip::ticksPerBar), 0.0f, 1.0f, static_cast<float> (getHeight()));
        }

        for (int i = 0; i < static_cast<int> (getClips().size()); ++i)
            if (getBounds (i).intersects (g.getClipBounds().toFloat()))
                paintClip (g, i);

        // The bar and track numbers stay in view while scrolling.
        const auto ruler = visible.withHeight (rulerHeight);
        g.setColour (C::raised);
        g.fillRect (ruler);
        g.setFont (Studio::Fonts::small());

        const int numberedEvery = barWidth < 28.0f ? 4 : 1;

        for (int bar = firstBar; bar < lastBar; ++bar)
        {
            const int x = juce::roundToInt (owner.tickToX (bar * PlaylistClip::ticksPerBar));
            g.setColour (C::textMuted.withAlpha (0.5f));
            g.fillRect (x, ruler.getY(), 1, rulerHeight);

            if (bar % numberedEvery == 0)
            {
                g.setColour (C::textMuted);
                g.drawText (juce::String (bar + 1), x + 4, ruler.getY(), 40, rulerHeight, juce::Justification::centredLeft);
            }
        }

        juce::Path marker;
        const float startX = owner.tickToX (owner.startBar * PlaylistClip::ticksPerBar);
        const auto rulerBottom = static_cast<float> (ruler.getBottom());
        marker.addTriangle (startX - 5.0f, rulerBottom - 7.0f, startX + 5.0f, rulerBottom - 7.0f, startX, rulerBottom);
        g.setColour (C::accent);
        g.fillPath (marker);

        if (owner.playheadTick >= 0)
            g.fillRect (owner.tickToX (owner.playheadTick), static_cast<float> (ruler.getY()), 2.0f, static_cast<float> (getHeight()));

        g.setColour (C::panel);
        g.fillRect (visible.withWidth (labelWidth));
        g.setColour (C::textMuted);

        for (int track = 0; track < PlaylistClip::numTracks; ++track)
            if (getTrackY (track) >= ruler.getY() + rulerHeight / 2)
                g.drawText (juce::String (track + 1), visible.getX(), getTrackY (track), labelWidth, trackHeight, juce::Justification::centred);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int index = findClip (e.position);
        drag = Drag::none;

        if (e.x < owner.viewport.getViewPositionX() + labelWidth)
            return;

        if (e.y < owner.viewport.getViewPositionY() + rulerHeight)
        {
            drag = Drag::ruler;
            owner.setStartBar (xToBar (e.position.x));

            if (owner.onStartBarChange != nullptr)
                owner.onStartBarChange();
        }
        else if (e.mods.isPopupMenu())
        {
            drag = Drag::erase;
            erase (index);
        }
        else if (index >= 0)
        {
            select (index);
            drag = Drag::move;
            grabbedBar = xToBar (e.position.x) - getClips()[static_cast<size_t> (index)].startBar;
        }
        else
        {
            getClips().push_back ({ owner.currentPattern, yToTrack (e.y), xToBar (e.position.x) });
            select (static_cast<int> (getClips().size()) - 1);
            drag = Drag::move;
            grabbedBar = 0;
            owner.changed();
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (drag == Drag::erase)
            erase (findClip (e.position));
        else if (drag == Drag::move)
            moveSelected (xToBar (e.position.x) - grabbedBar, yToTrack (e.y));
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        drag = Drag::none;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        // The first click of the two may have added the clip, which is meant to be edited then too.
        const int index = findClip (e.position);

        if (index >= 0 && ! e.mods.isPopupMenu() && e.y >= owner.viewport.getViewPositionY() + rulerHeight && owner.onOpenPattern != nullptr)
            owner.onOpenPattern (getClips()[static_cast<size_t> (index)].pattern);
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (owner.selected < 0)
            return false;

        const int code = key.getKeyCode();
        const auto clip = getClips()[static_cast<size_t> (owner.selected)];

        if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
            erase (owner.selected);
        else if (code == juce::KeyPress::leftKey)
            moveSelected (clip.startBar - 1, clip.track);
        else if (code == juce::KeyPress::rightKey)
            moveSelected (clip.startBar + 1, clip.track);
        else if (code == juce::KeyPress::upKey)
            moveSelected (clip.startBar, clip.track - 1);
        else if (code == juce::KeyPress::downKey)
            moveSelected (clip.startBar, clip.track + 1);
        else
            return false;

        return true;
    }

private:
    enum class Drag { none, move, erase, ruler };

    std::vector<PlaylistClip>& getClips() const    { return owner.project.playlist; }

    static int getTrackY (int track)               { return rulerHeight + track * trackHeight; }
    static int yToTrack (int y)                    { return juce::jlimit (0, PlaylistClip::numTracks - 1, (y - rulerHeight) / trackHeight); }

    int xToBar (float x) const
    {
        const float barWidth = owner.tickToX (PlaylistClip::ticksPerBar) - owner.tickToX (0);
        return juce::jlimit (0, PlaylistClip::maxBars - 1, static_cast<int> (std::floor ((x - owner.tickToX (0)) / barWidth)));
    }

    juce::Rectangle<float> getBounds (int index) const
    {
        const auto& clip = getClips()[static_cast<size_t> (index)];
        const int start = clip.startBar * PlaylistClip::ticksPerBar;
        const int length = owner.project.patterns[static_cast<size_t> (clip.pattern)].getLengthTicks();
        const float x = owner.tickToX (start);

        return juce::Rectangle<float> (x, static_cast<float> (getTrackY (clip.track)),
                                       juce::jmax (4.0f, owner.tickToX (start + length) - x), static_cast<float> (trackHeight)).reduced (0.5f, 1.0f);
    }

    int findClip (juce::Point<float> position) const
    {
        // The last one is drawn on top.
        for (int i = static_cast<int> (getClips().size()); --i >= 0;)
            if (getBounds (i).contains (position))
                return i;

        return -1;
    }

    void select (int index)
    {
        owner.selected = index;
        repaint();
    }

    void moveSelected (int bar, int track)
    {
        if (owner.selected < 0)
            return;

        auto& clip = getClips()[static_cast<size_t> (owner.selected)];
        const PlaylistClip moved { clip.pattern, juce::jlimit (0, PlaylistClip::numTracks - 1, track),
                                   juce::jlimit (0, PlaylistClip::maxBars - 1, bar) };

        if (moved == clip)
            return;

        clip = moved;
        owner.changed();
    }

    void erase (int index)
    {
        if (index < 0)
            return;

        getClips().erase (getClips().begin() + index);
        select (-1);
        owner.changed();
    }

    void paintClip (juce::Graphics& g, int index) const
    {
        const auto& clip = getClips()[static_cast<size_t> (index)];
        const auto& pattern = owner.project.patterns[static_cast<size_t> (clip.pattern)];
        const auto bounds = getBounds (index);
        const auto colour = C::lane (clip.pattern);
        const bool isSelected = index == owner.selected;

        g.setColour (colour.withMultipliedBrightness (0.55f));
        g.fillRoundedRectangle (bounds, 3.0f);
        g.setColour (isSelected ? C::text : colour);
        g.drawRoundedRectangle (bounds.reduced (0.5f), 3.0f, isSelected ? 1.5f : 1.0f);

        auto inner = bounds.reduced (3.0f, 2.0f);
        const auto nameArea = inner.removeFromTop (13.0f);
        g.setColour (C::text);
        g.setFont (Studio::Fonts::small());
        g.drawText (pattern.name, nameArea, juce::Justification::centredLeft, true);

        // A row for each drum lane, and one for the notes.
        const auto sequence = Sequence::fromPattern (pattern);
        const auto loopTicks = static_cast<float> (juce::jmax (1, sequence.lengthTicks));
        const float rowHeight = inner.getHeight() / static_cast<float> (DrumPattern::numLanes + 1);
        g.setColour (C::text.withAlpha (0.65f));

        for (size_t lane = 0; lane < sequence.hits.size(); ++lane)
            for (const auto& hit : sequence.hits[lane])
                g.fillRect (inner.getX() + inner.getWidth() * static_cast<float> (hit.tick) / loopTicks,
                            inner.getY() + rowHeight * static_cast<float> (lane), 1.5f, rowHeight - 0.5f);

        for (int channel = BeatProject::melodyChannel; channel < BeatProject::numChannels; ++channel)
            for (const auto& note : sequence.getNotes (channel))
                g.fillRect (inner.getX() + inner.getWidth() * static_cast<float> (note.startTick) / loopTicks,
                            inner.getBottom() - rowHeight,
                            juce::jmax (1.5f, inner.getWidth() * static_cast<float> (note.lengthTicks) / loopTicks - 0.5f), rowHeight - 0.5f);
    }

    PlaylistComponent& owner;
    Drag drag = Drag::none;
    int grabbedBar = 0;    // how far into the clip it is held
};

//==============================================================================
PlaylistComponent::PlaylistComponent (BeatProject& p)
    : project (p), grid (std::make_unique<Grid> (*this))
{
    zoomLabel.setText ("Zoom", juce::dontSendNotification);
    zoomLabel.setFont (Studio::Fonts::small());
    zoomLabel.setJustificationType (juce::Justification::centredRight);
    zoomLabel.setColour (juce::Label::textColourId, C::textMuted);
    addAndMakeVisible (zoomLabel);

    zoom.setSliderStyle (juce::Slider::LinearBar);
    zoom.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    zoom.setRange (12.0, 160.0, 1.0);
    zoom.setValue (48.0, juce::dontSendNotification);
    zoom.setDoubleClickReturnValue (true, 48.0);
    zoom.setTitle ("Zoom");
    zoom.setTooltip ("The width of a bar");
    zoom.onValueChange = [this]
    {
        // Keep the first visible bar in place.
        const auto oldWidth = static_cast<double> (grid->getWidth() - labelWidth);
        const auto oldX = static_cast<double> (viewport.getViewPositionX());
        updateGridSize();
        viewport.setViewPosition (juce::roundToInt (oldX * static_cast<double> (grid->getWidth() - labelWidth) / oldWidth),
                                  viewport.getViewPositionY());
    };
    addAndMakeVisible (zoom);

    viewport.setViewedComponent (grid.get(), false);
    viewport.setScrollBarsShown (true, true);
    addAndMakeVisible (viewport);
}

PlaylistComponent::~PlaylistComponent() = default;

void PlaylistComponent::setCurrentPattern (int index)
{
    currentPattern = index;
    repaint();
}

void PlaylistComponent::refresh()
{
    selected = -1;
    grid->repaint();
}

void PlaylistComponent::setStartBar (int bar)
{
    startBar = bar;
    grid->repaint();
}

void PlaylistComponent::setPlayheadTick (int tick)
{
    if (playheadTick == tick)
        return;

    for (const int t : { playheadTick, tick })
        if (t >= 0)
            grid->repaint (juce::roundToInt (tickToX (t)) - 2, 0, 6, grid->getHeight());

    playheadTick = tick;
}

float PlaylistComponent::tickToX (int tick) const
{
    return static_cast<float> (labelWidth + static_cast<double> (tick) / PlaylistClip::ticksPerBar * zoom.getValue());
}

void PlaylistComponent::updateGridSize()
{
    grid->setSize (juce::roundToInt (tickToX (PlaylistClip::maxBars * PlaylistClip::ticksPerBar)),
                   rulerHeight + PlaylistClip::numTracks * trackHeight);
    grid->repaint();
}

void PlaylistComponent::changed()
{
    grid->repaint();

    if (onChange != nullptr)
        onChange();
}

void PlaylistComponent::paint (juce::Graphics& g)
{
    Studio::drawPanel (g, getLocalBounds(), "PLAYLIST");

    g.setColour (C::textMuted);
    g.setFont (Studio::Fonts::small());
    g.drawText ("Click to place " + project.patterns[static_cast<size_t> (currentPattern)].name
                  + ", drag to move, right-click to delete, double-click to edit the pattern",
                getLocalBounds().removeFromTop (M::panelHeaderHeight).withTrimmedLeft (100).withRight (zoomLabel.getX()),
                juce::Justification::centredLeft, true);
}

void PlaylistComponent::resized()
{
    auto area = getLocalBounds();
    auto header = area.removeFromTop (M::panelHeaderHeight).reduced (M::padding, 4);

    zoom.setBounds (header.removeFromRight (110));
    zoomLabel.setBounds (header.removeFromRight (44));

    viewport.setBounds (area);
    updateGridSize();
}
