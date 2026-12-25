#pragma once

#include <JuceHeader.h>

/** Colours, metrics and fonts shared by the whole interface.

    Elevation comes from layered charcoal surfaces, 1px dark dividers and a faint
    top highlight. Amber marks active state; teal is used only by the engine badge.
*/
namespace Studio
{
    namespace Colours
    {
        const juce::Colour canvas        { 0xff111317 };
        const juce::Colour panel         { 0xff181b21 };
        const juce::Colour raised        { 0xff22262f };
        const juce::Colour divider       { 0xff0b0d10 };
        const juce::Colour bevel         { 0x12ffffff };

        const juce::Colour text          { 0xffe9e5dc };   // warm off-white
        const juce::Colour textMuted     { 0xff8b929e };
        const juce::Colour textOnAccent  { 0xff17110a };
        const juce::Colour accent        { 0xfff29a2e };
        const juce::Colour error         { 0xffd9645c };
        const juce::Colour ready         { 0xff3ec9a7 };

        const juce::Colour mute          { 0xffc4554d };
        const juce::Colour solo          { 0xffd9a83c };

        const juce::Colour padBeatA      { 0xff2b303a };   // beats 1 and 3
        const juce::Colour padBeatB      { 0xff20242c };   // beats 2 and 4

        /** One restrained identification colour per channel. */
        inline juce::Colour lane (int index)
        {
            const juce::uint32 colours[] { 0xffb8665c, 0xffb39657, 0xff5c9a8b, 0xff6b83ad, 0xff9a78b0, 0xff8a9e5b, 0xffb0708f };
            return juce::Colour (colours[static_cast<size_t> (index) % 7]);
        }
    }

    namespace Metrics
    {
        constexpr float cornerRadius = 4.0f;
        constexpr float borderThickness = 1.0f;

        constexpr int gap = 4;
        constexpr int padding = 8;
        constexpr int sectionGap = 16;

        constexpr int headerHeight = 52;
        constexpr int statusHeight = 22;
        constexpr int panelHeaderHeight = 30;
        constexpr int controlHeight = 28;
        constexpr int splitterHeight = 6;

        constexpr int laneMinHeight = 34;
        constexpr int laneMaxHeight = 60;
        constexpr int padMaxHeight = 34;
        constexpr int padGap = 3;
        constexpr int beatGap = 8;
        constexpr int knobSize = 32;
        constexpr int toggleSize = 22;
        constexpr int iconButtonWidth = 36;
        constexpr float transportIconSize = 12.0f;
    }

    namespace Fonts
    {
        inline juce::Font body()      { return juce::Font (juce::FontOptions (13.0f)); }
        inline juce::Font small()     { return juce::Font (juce::FontOptions (11.0f)); }
        inline juce::Font heading()   { return juce::Font (juce::FontOptions (12.0f, juce::Font::bold)); }
        inline juce::Font title()     { return juce::Font (juce::FontOptions (15.0f, juce::Font::bold)); }
    }

    /** Component properties that tell the look and feel how to draw a button. */
    namespace Properties
    {
        const juce::Identifier stepBeat  { "studioStepBeat" };    // beat 0-3: the button is a step pad
        const juce::Identifier velocity  { "studioVelocity" };    // 1-127: dims a lit pad for softer steps
        const juce::Identifier playhead  { "studioPlayhead" };    // true while playback is on this pad
        const juce::Identifier onColour  { "studioOnColour" };    // ARGB of a toggle's active state
    }

    /** A raised or recessed surface with a dark edge and a faint top highlight. */
    void drawSurface (juce::Graphics&, juce::Rectangle<float>, juce::Colour fill,
                      float cornerRadius = Metrics::cornerRadius);

    /** A panel with a titled header strip. */
    void drawPanel (juce::Graphics&, juce::Rectangle<int>, const juce::String& title);

    enum class Icon { play, stop, folder };

    void drawIcon (juce::Graphics&, Icon, juce::Rectangle<float>, juce::Colour);
}

//==============================================================================
class StudioLookAndFeel  : public juce::LookAndFeel_V4
{
public:
    StudioLookAndFeel();

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&,
                               bool isOver, bool isDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool isOver, bool isDown) override;
    juce::Font getTextButtonFont (juce::TextButton&, int height) override;

    void drawLabel (juce::Graphics&, juce::Label&) override;

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float position,
                           float startAngle, float endAngle, juce::Slider&) override;

    /** Bar sliders are drawn from the bottom or left, or from the middle if the range is symmetrical. */
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float position,
                           float minPosition, float maxPosition, juce::Slider::SliderStyle, juce::Slider&) override;

    void drawStretchableLayoutResizerBar (juce::Graphics&, int width, int height, bool isVerticalBar,
                                          bool isOver, bool isDragging) override;

    void drawDocumentWindowTitleBar (juce::DocumentWindow&, juce::Graphics&, int width, int height,
                                     int titleX, int titleWidth, const juce::Image* icon,
                                     bool drawTitleOnLeft) override;
};
