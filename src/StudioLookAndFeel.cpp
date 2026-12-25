#include "StudioLookAndFeel.h"

namespace C = Studio::Colours;
namespace M = Studio::Metrics;

namespace Studio
{
    void drawSurface (juce::Graphics& g, juce::Rectangle<float> bounds, juce::Colour fill, float radius)
    {
        bounds = bounds.reduced (M::borderThickness * 0.5f);

        g.setColour (fill);
        g.fillRoundedRectangle (bounds, radius);

        g.setColour (C::bevel);
        g.fillRect (bounds.getX() + radius, bounds.getY() + 1.0f, bounds.getWidth() - 2.0f * radius, 1.0f);

        g.setColour (C::divider);
        g.drawRoundedRectangle (bounds, radius, M::borderThickness);
    }

    void drawPanel (juce::Graphics& g, juce::Rectangle<int> bounds, const juce::String& title)
    {
        g.setColour (C::panel);
        g.fillRect (bounds);

        auto header = bounds.removeFromTop (M::panelHeaderHeight);
        g.setColour (C::raised);
        g.fillRect (header);
        g.setColour (C::bevel);
        g.fillRect (header.removeFromTop (1));
        g.setColour (C::divider);
        g.fillRect (header.removeFromBottom (1));

        g.setColour (C::text);
        g.setFont (Fonts::heading());
        g.drawText (title, header.withTrimmedLeft (M::padding), juce::Justification::centredLeft);
    }

    void drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour colour)
    {
        juce::Path path;

        if (icon == Icon::play)
        {
            path.addTriangle (area.getX() + area.getWidth() * 0.1f, area.getY(),
                              area.getRight(), area.getCentreY(),
                              area.getX() + area.getWidth() * 0.1f, area.getBottom());
        }
        else if (icon == Icon::stop)
        {
            path.addRoundedRectangle (area.reduced (area.getWidth() * 0.06f), 1.0f);
        }
        else
        {
            // A folder outline with its tab.
            path.startNewSubPath (area.getX(), area.getBottom());
            path.lineTo (area.getX(), area.getY() + area.getHeight() * 0.1f);
            path.lineTo (area.getX() + area.getWidth() * 0.38f, area.getY() + area.getHeight() * 0.1f);
            path.lineTo (area.getX() + area.getWidth() * 0.52f, area.getY() + area.getHeight() * 0.3f);
            path.lineTo (area.getRight(), area.getY() + area.getHeight() * 0.3f);
            path.lineTo (area.getRight(), area.getBottom());
            path.closeSubPath();

            g.setColour (colour);
            g.strokePath (path, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved));
            return;
        }

        g.setColour (colour);
        g.fillPath (path);
    }
}

//==============================================================================
StudioLookAndFeel::StudioLookAndFeel()
{
    setColourScheme ({ C::canvas, C::raised, C::panel,
                       C::divider, C::text, C::raised,
                       C::textOnAccent, C::accent, C::text });

    setColour (juce::ResizableWindow::backgroundColourId, C::canvas);
    setColour (juce::TextButton::buttonColourId, C::raised);
    setColour (juce::TextButton::buttonOnColourId, C::accent);
    setColour (juce::TextButton::textColourOffId, C::text);
    setColour (juce::TextButton::textColourOnId, C::textOnAccent);
    setColour (juce::Label::textColourId, C::text);
    setColour (juce::Slider::rotarySliderFillColourId, C::accent);
    setColour (juce::Slider::rotarySliderOutlineColourId, C::divider);
    setColour (juce::TooltipWindow::backgroundColourId, C::raised);
    setColour (juce::TooltipWindow::textColourId, C::text);
    setColour (juce::TooltipWindow::outlineColourId, C::divider);
    setColour (juce::BubbleComponent::backgroundColourId, C::raised);
    setColour (juce::BubbleComponent::outlineColourId, C::divider);
}

void StudioLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                              bool isOver, bool isDown)
{
    const auto bounds = button.getLocalBounds().toFloat();
    const bool isOn = button.getToggleState();
    const auto& properties = button.getProperties();
    const auto* beat = properties.getVarPointer (Studio::Properties::stepBeat);
    const juce::Colour onColour (static_cast<juce::uint32> (static_cast<juce::int64> (
        properties.getWithDefault (Studio::Properties::onColour, static_cast<juce::int64> (C::accent.getARGB())))));

    auto fill = beat == nullptr ? C::raised
                                : (static_cast<int> (*beat) % 2 == 0 ? C::padBeatA : C::padBeatB);

    if (isOn)
    {
        const auto velocity = static_cast<float> (properties.getWithDefault (Studio::Properties::velocity, 127));
        fill = fill.interpolatedWith (onColour, 0.35f + 0.65f * velocity / 127.0f);
    }

    if (isDown)
        fill = fill.darker (0.3f);
    else if (isOver)
        fill = fill.brighter (isOn ? 0.15f : 0.25f);

    Studio::drawSurface (g, bounds, fill);

    // Lit pads get a soft inner glow, brightest in the middle like an LED.
    if (beat != nullptr && isOn)
    {
        const auto inner = bounds.reduced (2.5f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0x70fff0c8), inner.getCentre(),
                                                 juce::Colour (0x00fff0c8), inner.getTopLeft(), true));
        g.fillRoundedRectangle (inner, 3.0f);
    }

    // The playhead is a light outline and top bar, unlike the amber of an enabled step.
    if (properties.getWithDefault (Studio::Properties::playhead, false))
    {
        g.setColour (C::text.withAlpha (isOn ? 0.25f : 0.14f));
        g.fillRoundedRectangle (bounds.reduced (1.0f), M::cornerRadius);
        g.setColour (C::text);
        g.drawRoundedRectangle (bounds.reduced (1.0f), M::cornerRadius, 1.5f);
        g.fillRect (bounds.reduced (5.0f, 3.0f).removeFromTop (2.0f));
    }

    if (button.hasKeyboardFocus (true))
    {
        g.setColour (C::textMuted);
        g.drawRoundedRectangle (bounds.reduced (2.0f), M::cornerRadius, M::borderThickness);
    }
}

void StudioLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    g.setFont (getTextButtonFont (button, button.getHeight()));
    g.setColour ((button.getToggleState() ? C::textOnAccent : C::text)
                    .withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.4f));
    g.drawText (button.getButtonText(), button.getLocalBounds(), juce::Justification::centred, true);
}

juce::Font StudioLookAndFeel::getTextButtonFont (juce::TextButton&, int height)
{
    return height <= M::toggleSize ? Studio::Fonts::heading() : Studio::Fonts::body();
}

void StudioLookAndFeel::drawLabel (juce::Graphics& g, juce::Label& label)
{
    const auto area = label.getBorderSize().subtractedFrom (label.getLocalBounds());
    const auto font = label.getFont();
    g.setFont (font);
    g.setColour (label.findColour (juce::Label::textColourId));

    // One line, with an ellipsis when the text does not fit. Only text that starts at the top wraps.
    if (label.getJustificationType().testFlags (juce::Justification::top))
        g.drawFittedText (label.getText(), area, label.getJustificationType(),
                          juce::jmax (1, static_cast<int> (static_cast<float> (area.getHeight()) / font.getHeight())), 1.0f);
    else
        g.drawText (label.getText(), area, label.getJustificationType(), true);
}

void StudioLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                          float position, float startAngle, float endAngle, juce::Slider& slider)
{
    const auto area = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (2.0f);
    const float radius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f;
    const auto centre = area.getCentre();
    const float angle = startAngle + position * (endAngle - startAngle);

    // Bipolar controls such as pan draw their arc from the middle.
    const bool bipolar = slider.getMinimum() < 0.0 && juce::exactlyEqual (slider.getMaximum(), -slider.getMinimum());
    const float origin = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;

    const auto arc = [&] (float from, float to, juce::Colour colour)
    {
        juce::Path path;
        path.addCentredArc (centre.x, centre.y, radius - 1.5f, radius - 1.5f, 0.0f, from, to, true);
        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
    };

    arc (startAngle, endAngle, C::divider);
    arc (juce::jmin (origin, angle), juce::jmax (origin, angle), C::accent);

    const float capRadius = radius - 5.0f;
    const auto cap = juce::Rectangle<float> (capRadius * 2.0f, capRadius * 2.0f).withCentre (centre);
    g.setColour (slider.isMouseOverOrDragging() ? C::raised.brighter (0.25f) : C::raised);
    g.fillEllipse (cap);
    g.setColour (C::divider);
    g.drawEllipse (cap, M::borderThickness);

    g.setColour (C::text);
    g.drawLine ({ centre.getPointOnCircumference (capRadius * 0.25f, angle),
                  centre.getPointOnCircumference (capRadius * 0.9f, angle) }, 1.8f);

    if (slider.hasKeyboardFocus (false))
    {
        g.setColour (C::textMuted);
        g.drawEllipse (cap.expanded (1.5f), M::borderThickness);
    }
}

void StudioLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                          float position, float minPosition, float maxPosition,
                                          juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style == juce::Slider::LinearVertical)
    {
        // A mixer fader: a slot with a mark at 0 dB, and a cap.
        const auto slot = juce::Rectangle<int> (x, y, width, height).toFloat().withSizeKeepingCentre (4.0f, static_cast<float> (height));
        g.setColour (C::canvas);
        g.fillRoundedRectangle (slot, 2.0f);

        g.setColour (C::textMuted.withAlpha (0.6f));
        g.fillRect (juce::Rectangle<float> (static_cast<float> (width) - 8.0f, 1.0f)
                        .withCentre ({ slot.getCentreX(), slider.getPositionOfValue (0.0) }));

        const auto cap = juce::Rectangle<float> (juce::jmin (26.0f, static_cast<float> (width)), 14.0f)
                             .withCentre ({ slot.getCentreX(), position });
        Studio::drawSurface (g, cap, slider.isMouseOverOrDragging() ? C::padBeatA.brighter (0.25f) : C::padBeatA, 2.0f);
        g.setColour (slider.hasKeyboardFocus (true) ? C::text : C::accent);
        g.fillRect (cap.withSizeKeepingCentre (cap.getWidth() - 6.0f, 2.0f));
        return;
    }

    if (! slider.isBar())
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, position, minPosition, maxPosition, style, slider);
        return;
    }

    const auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
    Studio::drawSurface (g, slider.getLocalBounds().toFloat(), C::canvas);

    const bool bipolar = slider.getMinimum() < 0.0 && juce::exactlyEqual (slider.getMaximum(), -slider.getMinimum());

    if (slider.isEnabled())
    {
        const bool horizontal = slider.isHorizontal();
        const float origin = bipolar ? (horizontal ? area.getCentreX() : area.getCentreY())
                                     : (horizontal ? area.getX() : area.getBottom());
        const auto bar = horizontal
            ? area.withLeft (juce::jmin (origin, position)).withRight (juce::jmax (origin, position))
            : area.withTop (juce::jmin (origin, position) - 1.0f).withBottom (juce::jmax (origin, position) + 1.0f)
                  .getIntersection (area);

        g.setColour (slider.findColour (juce::Slider::trackColourId)
                         .withMultipliedAlpha (slider.isMouseOverOrDragging() ? 1.0f : 0.8f));
        g.fillRect (bar.reduced (1.0f, 0.0f));
    }

    if (bipolar)
    {
        g.setColour (C::textMuted.withAlpha (0.5f));
        g.fillRect (slider.isHorizontal() ? area.withSizeKeepingCentre (1.0f, area.getHeight())
                                          : area.withSizeKeepingCentre (area.getWidth(), 1.0f));
    }

    if (slider.hasKeyboardFocus (true))
    {
        g.setColour (C::textMuted);
        g.drawRoundedRectangle (slider.getLocalBounds().toFloat().reduced (1.0f), M::cornerRadius, M::borderThickness);
    }
}

void StudioLookAndFeel::drawStretchableLayoutResizerBar (juce::Graphics& g, int width, int height,
                                                         bool, bool isOver, bool isDragging)
{
    g.fillAll (C::divider);
    g.setColour (isDragging ? C::accent : C::textMuted.withAlpha (isOver ? 0.9f : 0.35f));
    g.fillRoundedRectangle (juce::Rectangle<float> (40.0f, 2.0f)
                                .withCentre ({ width * 0.5f, height * 0.5f }), 1.0f);
}

void StudioLookAndFeel::drawDocumentWindowTitleBar (juce::DocumentWindow& window, juce::Graphics& g,
                                                    int width, int height, int, int,
                                                    const juce::Image*, bool)
{
    g.fillAll (C::raised);   // matches the window buttons
    g.setColour (C::textMuted);
    g.setFont (Studio::Fonts::body());
    g.drawText (window.getName(), 0, 0, width, height, juce::Justification::centred, true);
}
