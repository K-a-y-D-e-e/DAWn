#pragma once

#include <JuceHeader.h>
#include "DrumPattern.h"
#include "StudioLookAndFeel.h"

/** Edits the velocity or timing of each step of one lane, and the pattern's swing.

    Each step has a vertical slider below its pad, so dragging, the mouse wheel, arrow
    keys and double-click to reset all work. Steps that are off cannot be edited.
*/
class StepEditorComponent  : public juce::Component
{
public:
    static constexpr int preferredHeight = 130;
    static constexpr double maxSwingPercent = 75.0;

    explicit StepEditorComponent (DrumPattern& patternToEdit)  : pattern (&patternToEdit)
    {
        for (auto* button : { &velocityButton, &timingButton })
        {
            button->setClickingTogglesState (true);
            button->setRadioGroupId (1);
            button->onClick = [this] { refresh(); };
            addAndMakeVisible (button);
        }

        velocityButton.setToggleState (true, juce::dontSendNotification);
        velocityButton.setTooltip ("Edit how hard each step hits");
        timingButton.setTooltip ("Move each step earlier or later than the grid");

        swingLabel.setText ("Swing", juce::dontSendNotification);
        swingLabel.setFont (Studio::Fonts::small());
        swingLabel.setJustificationType (juce::Justification::centredRight);
        swingLabel.setColour (juce::Label::textColourId, Studio::Colours::textMuted);
        addAndMakeVisible (swingLabel);

        swing.setSliderStyle (juce::Slider::LinearBar);
        swing.setRange (DrumPattern::straightSwingPercent, maxSwingPercent, 0.5);
        swing.setDoubleClickReturnValue (true, DrumPattern::straightSwingPercent);
        swing.setTitle ("Swing");
        swing.setTooltip ("Delays every second step. 50% is straight, 66% is a triplet feel. Double-click to reset.");
        swing.textFromValueFunction = [] (double percent) { return juce::String (percent, 1) + "%"; };
        swing.updateText();
        swing.onValueChange = [this]
        {
            pattern->setSwingPercent (swing.getValue());
            changed();
        };
        addAndMakeVisible (swing);

        for (int step = 0; step < DrumPattern::numSteps; ++step)
        {
            auto& slider = sliderAt (step);
            slider.setSliderStyle (juce::Slider::LinearBarVertical);
            slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
            slider.setPopupDisplayEnabled (true, false, nullptr);
            slider.onValueChange = [this, step] { sliderMoved (step); };
            addAndMakeVisible (slider);
        }

        refresh();
    }

    /** Called after an edit has been written to the pattern-> */
    std::function<void()> onChange;

    /** Gives the horizontal bounds of a step's pad, in this component's coordinates. */
    std::function<juce::Range<int> (int step)> getStepColumn;

    /** Edits another pattern from now on. It must outlive its use here. */
    void setPattern (DrumPattern& patternToEdit)
    {
        pattern = &patternToEdit;
        refresh();
    }

    void setLane (int newLane)
    {
        lane = newLane;
        refresh();
    }

    /** Updates the controls after the pattern has been changed elsewhere. */
    void refresh()
    {
        const bool editsTiming = timingButton.getToggleState();
        const auto& info = pattern->getLane (lane);

        swing.setValue (pattern->getSwingPercent(), juce::dontSendNotification);

        for (int step = 0; step < DrumPattern::numSteps; ++step)
        {
            const auto& s = pattern->getStep (lane, step);
            auto& slider = sliderAt (step);

            if (editsTiming)
            {
                // A step can move by less than one step. The middle of the travel is the most precise.
                const double limit = pattern->getStepLengthTicks() - 1;
                slider.setNormalisableRange ({ -limit, limit, 1.0, 0.5, true });
                slider.setDoubleClickReturnValue (true, 0.0);
                slider.textFromValueFunction = [] (double ticks)
                {
                    const int t = juce::roundToInt (ticks);
                    return t == 0 ? juce::String ("On the grid")
                                  : juce::String (std::abs (t)) + (t < 0 ? " ticks early" : " ticks late");
                };
                slider.setValue (s.microOffsetTicks, juce::dontSendNotification);
            }
            else
            {
                slider.setNormalisableRange ({ 1.0, 127.0, 1.0 });
                slider.setDoubleClickReturnValue (true, DrumPattern::defaultVelocity);
                slider.textFromValueFunction = [] (double velocity) { return "Velocity " + juce::String (juce::roundToInt (velocity)); };
                slider.setValue (s.velocity, juce::dontSendNotification);
            }

            slider.setColour (juce::Slider::trackColourId, Studio::Colours::lane (lane));
            slider.setTitle (juce::String (info.name) + " step " + juce::String (step + 1)
                               + (editsTiming ? " timing" : " velocity"));
            slider.setEnabled (s.enabled);
        }

        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        Studio::drawPanel (g, getLocalBounds(), "STEP EDITOR: " + juce::String (pattern->getLane (lane).name).toUpperCase());

        g.setColour (Studio::Colours::textMuted);
        g.setFont (Studio::Fonts::small());
        g.drawFittedText (timingButton.getToggleState()
                              ? "Up is late, down is early.\nDouble-click a bar to put it back on the grid."
                              : "Drag a bar to set how hard its step hits.\nClick a channel name to edit that channel.",
                          getLocalBounds().withTrimmedTop (Studio::Metrics::panelHeaderHeight)
                              .withRight (sliderAt (0).getX())
                              .reduced (Studio::Metrics::sectionGap, Studio::Metrics::padding),
                          juce::Justification::centredLeft, 4);
    }

    void resized() override
    {
        namespace M = Studio::Metrics;

        auto area = getLocalBounds();
        auto header = area.removeFromTop (M::panelHeaderHeight).reduced (M::padding, 4);

        swing.setBounds (header.removeFromRight (120));
        header.removeFromRight (M::gap);
        swingLabel.setBounds (header.removeFromRight (50));
        header.removeFromRight (M::sectionGap);
        timingButton.setBounds (header.removeFromRight (80));
        header.removeFromRight (M::gap);
        velocityButton.setBounds (header.removeFromRight (80));

        area.reduce (0, M::padding);

        for (int step = 0; step < DrumPattern::numSteps; ++step)
            if (getStepColumn != nullptr)
                sliderAt (step).setBounds (area.withX (getStepColumn (step).getStart())
                                               .withWidth (getStepColumn (step).getLength()));
    }

private:
    void sliderMoved (int step)
    {
        const int value = juce::roundToInt (sliderAt (step).getValue());

        if (timingButton.getToggleState())
            pattern->setMicroOffsetTicks (lane, step, value);
        else
            pattern->setVelocity (lane, step, value);

        changed();
    }

    void changed()
    {
        if (onChange != nullptr)
            onChange();
    }

    juce::Slider& sliderAt (int step)    { return sliders[static_cast<size_t> (step)]; }

    DrumPattern* pattern;
    int lane = 0;
    juce::TextButton velocityButton { "Velocity" }, timingButton { "Timing" };
    juce::Label swingLabel;
    juce::Slider swing;
    std::array<juce::Slider, DrumPattern::numSteps> sliders;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StepEditorComponent)
};
