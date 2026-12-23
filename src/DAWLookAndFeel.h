#pragma once

#include <JuceHeader.h>

/** Colours, spacing and type sizes shared by the whole interface.

    Orange is reserved for active and selected states.
*/
namespace DAWTheme
{
    namespace Colours
    {
        const juce::Colour background    { 0xff101113 };   // empty editor space
        const juce::Colour toolbar       { 0xff1c1e21 };
        const juce::Colour panel         { 0xff17191c };
        const juce::Colour panelHeader   { 0xff1f2225 };
        const juce::Colour border        { 0xff2d3034 };

        const juce::Colour control       { 0xff282b30 };
        const juce::Colour controlHover  { 0xff33373d };
        const juce::Colour controlDown   { 0xff1f2226 };

        const juce::Colour stepBeatA     { 0xff34383e };   // beats 1 and 3
        const juce::Colour stepBeatB     { 0xff26292e };   // beats 2 and 4

        const juce::Colour text          { 0xffd8dadd };
        const juce::Colour textMuted     { 0xff82878e };
        const juce::Colour textOnAccent  { 0xff15110c };
        const juce::Colour error         { 0xffe5736b };
        const juce::Colour accent        { 0xfff28c28 };
    }

    namespace Spacing
    {
        constexpr int small = 4;
        constexpr int medium = 8;
        constexpr int large = 16;

        constexpr int toolbarHeight = 36;
        constexpr int transportHeight = 40;
        constexpr int statusHeight = 24;
        constexpr int panelHeaderHeight = 26;
        constexpr int controlHeight = 26;
        constexpr int laneHeight = 34;
    }

    namespace Fonts
    {
        inline juce::Font body()      { return juce::Font (juce::FontOptions (13.0f)); }
        inline juce::Font small()     { return juce::Font (juce::FontOptions (11.0f)); }
        inline juce::Font heading()   { return juce::Font (juce::FontOptions (12.0f, juce::Font::bold)); }
        inline juce::Font title()     { return juce::Font (juce::FontOptions (14.0f, juce::Font::bold)); }
    }

    /** Component property marking a button as a sequencer step. Its value is the beat (0-3). */
    const juce::Identifier stepBeatProperty { "dawStepBeat" };
}

//==============================================================================
class DAWLookAndFeel  : public juce::LookAndFeel_V4
{
public:
    DAWLookAndFeel()
    {
        namespace C = DAWTheme::Colours;

        setColourScheme ({ C::background, C::toolbar, C::panel,
                           C::border, C::text, C::control,
                           C::textOnAccent, C::accent, C::text });

        setColour (juce::ResizableWindow::backgroundColourId, C::background);
        setColour (juce::TextButton::buttonColourId, C::control);
        setColour (juce::TextButton::buttonOnColourId, C::accent);
        setColour (juce::TextButton::textColourOffId, C::text);
        setColour (juce::TextButton::textColourOnId, C::textOnAccent);
        setColour (juce::Label::textColourId, C::text);
        setColour (juce::Slider::textBoxTextColourId, C::text);
        setColour (juce::Slider::textBoxBackgroundColourId, C::background);
        setColour (juce::Slider::textBoxOutlineColourId, C::border);
        setColour (juce::Slider::textBoxHighlightColourId, C::accent.withAlpha (0.4f));
        setColour (juce::TooltipWindow::backgroundColourId, C::panelHeader);
        setColour (juce::TooltipWindow::textColourId, C::text);
        setColour (juce::TooltipWindow::outlineColourId, C::border);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                               bool isOver, bool isDown) override
    {
        namespace C = DAWTheme::Colours;

        const auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
        const bool isOn = button.getToggleState();
        const auto* beat = button.getProperties().getVarPointer (DAWTheme::stepBeatProperty);

        auto fill = C::control;

        if (beat != nullptr)
            fill = static_cast<int> (*beat) % 2 == 0 ? C::stepBeatA : C::stepBeatB;

        if (isOn)
            fill = C::accent;

        if (isDown)
            fill = isOn ? fill.darker (0.2f) : C::controlDown;
        else if (isOver)
            fill = isOn ? fill.brighter (0.15f) : fill.brighter (0.12f);

        g.setColour (fill);
        g.fillRoundedRectangle (bounds, 2.0f);

        g.setColour (button.hasKeyboardFocus (true) ? C::textMuted : C::border.darker (0.4f));
        g.drawRoundedRectangle (bounds, 2.0f, 1.0f);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int) override    { return DAWTheme::Fonts::body(); }
};
