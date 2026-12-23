#pragma once

#include <JuceHeader.h>
#include "StudioLookAndFeel.h"

/** A button showing a vector icon. Its title is the accessible name and tooltip. */
class IconButton  : public juce::Button
{
public:
    IconButton (const juce::String& name, Studio::Icon iconToUse)  : juce::Button (name), icon (iconToUse)
    {
        setTitle (name);
        setTooltip (name);
    }

    void paintButton (juce::Graphics& g, bool isOver, bool isDown) override
    {
        getLookAndFeel().drawButtonBackground (g, *this, {}, isOver, isDown);

        const auto size = icon == Studio::Icon::folder ? 13.0f : Studio::Metrics::transportIconSize;
        Studio::drawIcon (g, icon, getLocalBounds().toFloat().withSizeKeepingCentre (size, size),
                          getToggleState() ? Studio::Colours::textOnAccent : Studio::Colours::text);
    }

private:
    const Studio::Icon icon;
};

//==============================================================================
/** A seven-segment tempo display that is adjusted by dragging vertically.

    It is a Slider, so it keeps the usual range, keyboard and accessibility behaviour.
*/
class BpmReadout  : public juce::Slider
{
public:
    BpmReadout()
    {
        setSliderStyle (juce::Slider::RotaryVerticalDrag);
        setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        setMouseDragSensitivity (600);   // pixels for the whole range: about 2 per BPM
        setTitle ("Tempo (BPM)");
        setTooltip ("Tempo in BPM. Drag up or down to change it.");
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        setWantsKeyboardFocus (true);
    }

    void paint (juce::Graphics& g) override
    {
        namespace C = Studio::Colours;

        const auto bounds = getLocalBounds().toFloat();
        Studio::drawSurface (g, bounds, C::divider);

        if (isMouseOverOrDragging() || hasKeyboardFocus (false))
        {
            g.setColour (C::accent.withAlpha (0.6f));
            g.drawRoundedRectangle (bounds.reduced (1.0f), Studio::Metrics::cornerRadius, 1.0f);
        }

        g.setColour (C::textMuted);
        g.setFont (Studio::Fonts::small());
        auto area = getLocalBounds().reduced (6, 5);
        g.drawText ("BPM", area.removeFromRight (24), juce::Justification::bottomRight);

        const int value = juce::roundToInt (getValue());

        for (int i = 2; i >= 0; --i)
        {
            const int divisor = i == 2 ? 100 : (i == 1 ? 10 : 1);
            const int digit = value >= divisor || divisor == 1 ? (value / divisor) % 10 : -1;
            drawDigit (g, area.removeFromLeft (area.getWidth() / (i + 1)).reduced (2, 0).toFloat(), digit);
        }
    }

private:
    static void drawDigit (juce::Graphics& g, juce::Rectangle<float> r, int digit)
    {
        // Segments a-g as bits 0-6: top, upper right, lower right, bottom, lower left, upper left, middle.
        static constexpr int segmentsForDigit[] { 0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f };
        const int lit = digit < 0 ? 0 : segmentsForDigit[digit];

        constexpr float t = 2.2f;
        const float x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight(), half = h * 0.5f;

        const juce::Rectangle<float> segments[]
        {
            { x + t,     y,                   w - 2 * t, t },
            { x + w - t, y + t,               t,         half - t * 1.5f },
            { x + w - t, y + half + t * 0.5f, t,         half - t * 1.5f },
            { x + t,     y + h - t,           w - 2 * t, t },
            { x,         y + half + t * 0.5f, t,         half - t * 1.5f },
            { x,         y + t,               t,         half - t * 1.5f },
            { x + t,     y + half - t * 0.5f, w - 2 * t, t }
        };

        for (int i = 0; i < 7; ++i)
        {
            g.setColour ((lit & (1 << i)) != 0 ? Studio::Colours::accent
                                               : Studio::Colours::accent.withAlpha (0.08f));
            g.fillRect (segments[i]);
        }
    }
};

//==============================================================================
/** Small badge showing whether the engine is available. */
class EngineStatusBadge  : public juce::Component,
                           public juce::SettableTooltipClient
{
public:
    void setReady (bool isReady)
    {
        ready = isReady;
        setTitle (ready ? "Engine Ready" : "Engine Unavailable");
        setTooltip (ready ? "Tracktion Engine is running" : "Tracktion Engine has no Edit");
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto colour = ready ? Studio::Colours::ready : Studio::Colours::error;
        const auto bounds = getLocalBounds().toFloat();
        Studio::drawSurface (g, bounds, Studio::Colours::panel, bounds.getHeight() * 0.5f);

        const auto dot = juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ 14.0f, bounds.getCentreY() });
        g.setColour (colour.withAlpha (0.18f));
        g.fillEllipse (dot.expanded (4.0f));
        g.setColour (colour);
        g.fillEllipse (dot);

        g.setFont (Studio::Fonts::small());
        g.drawText (ready ? "Engine Ready" : "Engine Unavailable",
                    getLocalBounds().withTrimmedLeft (25).withTrimmedRight (6),
                    juce::Justification::centredLeft);
    }

private:
    bool ready = false;
};
