#pragma once

#include <JuceHeader.h>
#include "StudioLookAndFeel.h"

/** Reserved space for later milestones. Deliberately has no controls. */
class DockPlaceholder  : public juce::Component
{
public:
    DockPlaceholder()    { setTitle ("AI Co-Producer and Mixer Dock (not yet implemented)"); }

    void paint (juce::Graphics& g) override
    {
        Studio::drawPanel (g, getLocalBounds(), "AI Co-Producer & Mixer Dock");

        auto body = getLocalBounds().withTrimmedTop (Studio::Metrics::panelHeaderHeight)
                                    .reduced (Studio::Metrics::padding);
        Studio::drawSurface (g, body.toFloat(), Studio::Colours::canvas);

        auto text = body.withSizeKeepingCentre (body.getWidth(), 38);
        g.setColour (Studio::Colours::textMuted);
        g.setFont (Studio::Fonts::body());
        g.drawText ("Reserved for Milestone 3 (mixer) and Milestone 4 (AI Co-Producer)",
                    text.removeFromTop (20), juce::Justification::centred);
        g.setFont (Studio::Fonts::small());
        g.drawText ("Not yet implemented", text, juce::Justification::centred);
    }
};
