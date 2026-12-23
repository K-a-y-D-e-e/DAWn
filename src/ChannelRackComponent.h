#pragma once

#include <JuceHeader.h>
#include "DAWLookAndFeel.h"
#include "DrumPattern.h"

/** Panel with a sample slot and a row of step buttons for each lane of a DrumPattern. */
class ChannelRackComponent  : public juce::Component
{
public:
    explicit ChannelRackComponent (DrumPattern& patternToEdit)  : pattern (patternToEdit)
    {
        for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
        {
            auto& label = labels[static_cast<size_t> (lane)];
            label.setText (pattern.getLane (lane).name, juce::dontSendNotification);
            label.setFont (DAWTheme::Fonts::body());
            addAndMakeVisible (label);

            auto& loadButton = loadButtons[static_cast<size_t> (lane)];
            loadButton.setButtonText ("Load");
            loadButton.setTitle ("Load sample for " + juce::String (pattern.getLane (lane).name));
            loadButton.onClick = [this, lane] { if (onLoadSample) onLoadSample (lane); };
            addAndMakeVisible (loadButton);

            auto& sampleLabel = sampleLabels[static_cast<size_t> (lane)];
            sampleLabel.setText ("No sample", juce::dontSendNotification);
            sampleLabel.setFont (DAWTheme::Fonts::small());
            sampleLabel.setColour (juce::Label::textColourId, DAWTheme::Colours::textMuted);
            sampleLabel.setMinimumHorizontalScale (1.0f);   // truncate, don't squash
            addAndMakeVisible (sampleLabel);

            for (int step = 0; step < DrumPattern::numSteps; ++step)
            {
                auto& button = buttonAt (lane, step);

                button.setTitle (juce::String (pattern.getLane (lane).name) + " step " + juce::String (step + 1));
                button.getProperties().set (DAWTheme::stepBeatProperty, step / 4);
                button.setClickingTogglesState (true);
                button.setToggleState (pattern.getStep (lane, step).enabled, juce::dontSendNotification);
                button.onClick = [this, lane, step]
                {
                    pattern.setEnabled (lane, step, buttonAt (lane, step).getToggleState());
                };

                addAndMakeVisible (button);
            }
        }
    }

    /** The height needed to show every lane. */
    static constexpr int getPreferredHeight()
    {
        return DAWTheme::Spacing::panelHeaderHeight
                 + DrumPattern::numLanes * DAWTheme::Spacing::laneHeight
                 + 2 * DAWTheme::Spacing::small;
    }

    /** Called when the user asks to load a sample for a lane. */
    std::function<void (int lane)> onLoadSample;

    void setSample (int lane, const juce::File& file)
    {
        auto& label = sampleLabels[static_cast<size_t> (lane)];
        label.setText (file.getFileName(), juce::dontSendNotification);
        label.setTooltip (file.getFullPathName());
        label.setColour (juce::Label::textColourId, DAWTheme::Colours::text);
    }

    /** Updates the buttons after the pattern has been changed elsewhere. */
    void refresh()
    {
        for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
            for (int step = 0; step < DrumPattern::numSteps; ++step)
                buttonAt (lane, step).setToggleState (pattern.getStep (lane, step).enabled,
                                                      juce::dontSendNotification);
    }

    void paint (juce::Graphics& g) override
    {
        namespace C = DAWTheme::Colours;
        namespace S = DAWTheme::Spacing;

        g.fillAll (C::panel);

        auto area = getLocalBounds();
        auto header = area.removeFromTop (S::panelHeaderHeight);
        g.setColour (C::panelHeader);
        g.fillRect (header);

        g.setColour (C::text);
        g.setFont (DAWTheme::Fonts::heading());
        g.drawText ("CHANNEL RACK", header.withTrimmedLeft (S::medium), juce::Justification::centredLeft);

        // Beat numbers above the grid.
        g.setColour (C::textMuted);
        g.setFont (DAWTheme::Fonts::small());

        for (int step = 0; step < DrumPattern::numSteps; step += 4)
            g.drawText (juce::String (step / 4 + 1),
                        buttonAt (0, step).getBounds().withY (header.getY()).withHeight (header.getHeight()),
                        juce::Justification::centred);

        g.setColour (C::border);
        g.drawHorizontalLine (header.getBottom() - 1, 0.0f, static_cast<float> (getWidth()));

        for (int lane = 1; lane < DrumPattern::numLanes; ++lane)
            g.drawHorizontalLine (header.getBottom() + S::small + lane * S::laneHeight,
                                  0.0f, static_cast<float> (getWidth()));

        g.drawRect (getLocalBounds());
    }

    void resized() override
    {
        namespace S = DAWTheme::Spacing;

        auto area = getLocalBounds();
        area.removeFromTop (S::panelHeaderHeight + S::small);
        area.reduce (S::medium, 0);

        for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
        {
            auto row = area.removeFromTop (S::laneHeight);
            const auto index = static_cast<size_t> (lane);

            labels[index].setBounds (row.removeFromLeft (84));
            loadButtons[index].setBounds (row.removeFromLeft (44).withSizeKeepingCentre (44, 22));
            row.removeFromLeft (S::small);
            sampleLabels[index].setBounds (row.removeFromLeft (110));
            row.removeFromLeft (S::medium);

            // Steps fill the width, with a wider gap between beats.
            constexpr int beatGap = 6, stepGap = 3;
            const int stepWidth = juce::jmin (48, (row.getWidth() - 3 * beatGap) / DrumPattern::numSteps);

            for (int step = 0; step < DrumPattern::numSteps; ++step)
            {
                if (step > 0 && step % 4 == 0)
                    row.removeFromLeft (beatGap);

                buttonAt (lane, step).setBounds (row.removeFromLeft (stepWidth)
                                                    .withTrimmedRight (stepGap)
                                                    .reduced (0, S::small));
            }
        }
    }

private:
    juce::TextButton& buttonAt (int lane, int step)
    {
        return buttons[static_cast<size_t> (lane * DrumPattern::numSteps + step)];
    }

    DrumPattern& pattern;
    std::array<juce::Label, DrumPattern::numLanes> labels, sampleLabels;
    std::array<juce::TextButton, DrumPattern::numLanes> loadButtons;
    std::array<juce::TextButton, DrumPattern::numLanes * DrumPattern::numSteps> buttons;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChannelRackComponent)
};
