#pragma once

#include <JuceHeader.h>
#include "DrumPattern.h"

/** Grid of step buttons that views and edits a DrumPattern. */
class ChannelRackComponent  : public juce::Component
{
public:
    explicit ChannelRackComponent (DrumPattern& patternToEdit)  : pattern (patternToEdit)
    {
        for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
        {
            auto& label = labels[static_cast<size_t> (lane)];
            label.setText (pattern.getLane (lane).name, juce::dontSendNotification);
            label.setColour (juce::Label::textColourId, juce::Colours::white);
            addAndMakeVisible (label);

            for (int step = 0; step < DrumPattern::numSteps; ++step)
            {
                auto& button = buttonAt (lane, step);
                const bool firstHalfOfBar = (step / 4) % 2 == 0;

                button.setTitle (juce::String (pattern.getLane (lane).name) + " step " + juce::String (step + 1));
                button.setClickingTogglesState (true);
                button.setToggleState (pattern.getStep (lane, step).enabled, juce::dontSendNotification);
                button.setColour (juce::TextButton::buttonColourId,
                                  juce::Colour (firstHalfOfBar ? 0xff3a3f47 : 0xff2b2f35));
                button.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffff8c1a));
                button.onClick = [this, lane, step]
                {
                    pattern.setEnabled (lane, step, buttonAt (lane, step).getToggleState());
                };

                addAndMakeVisible (button);
            }
        }
    }

    /** Updates the buttons after the pattern has been changed elsewhere. */
    void refresh()
    {
        for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
            for (int step = 0; step < DrumPattern::numSteps; ++step)
                buttonAt (lane, step).setToggleState (pattern.getStep (lane, step).enabled,
                                                      juce::dontSendNotification);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        const int rowHeight = area.getHeight() / DrumPattern::numLanes;

        for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
        {
            auto row = area.removeFromTop (rowHeight);
            labels[static_cast<size_t> (lane)].setBounds (row.removeFromLeft (110));
            const int stepWidth = row.getWidth() / DrumPattern::numSteps;

            for (int step = 0; step < DrumPattern::numSteps; ++step)
                buttonAt (lane, step).setBounds (row.removeFromLeft (stepWidth).reduced (3, 8));
        }
    }

private:
    juce::TextButton& buttonAt (int lane, int step)
    {
        return buttons[static_cast<size_t> (lane * DrumPattern::numSteps + step)];
    }

    DrumPattern& pattern;
    std::array<juce::Label, DrumPattern::numLanes> labels;
    std::array<juce::TextButton, DrumPattern::numLanes * DrumPattern::numSteps> buttons;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChannelRackComponent)
};
