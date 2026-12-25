#pragma once

#include <JuceHeader.h>
#include "BeatProject.h"
#include "StudioLookAndFeel.h"

/** The volume, pan, mute and solo controls of one channel. The Channel Rack and the mixer
    each have a set, and the owner keeps them the same.
*/
class MixerControls
{
public:
    MixerControls (const juce::String& channelName, juce::Slider::SliderStyle volumeStyle)
    {
        setUpSlider (volume, volumeStyle, "Volume " + channelName, ChannelSettings::minVolumeDb, ChannelSettings::maxVolumeDb, 0.1);
        volume.textFromValueFunction = [] (double db) { return juce::String (db, 1) + " dB"; };
        volume.setSkewFactorFromMidPoint (-12.0);

        setUpSlider (pan, juce::Slider::RotaryHorizontalVerticalDrag, "Pan " + channelName, -1.0, 1.0, 0.01);
        pan.textFromValueFunction = [] (double value)
        {
            const int percent = juce::roundToInt (std::abs (value) * 100.0);
            return percent == 0 ? juce::String ("Centre")
                                : juce::String (percent) + (value < 0 ? "% left" : "% right");
        };

        setUpToggle (mute, "Mute " + channelName, Studio::Colours::mute);
        setUpToggle (solo, "Solo " + channelName, Studio::Colours::solo);
        updateTooltips();
    }

    juce::Slider volume, pan;
    juce::TextButton mute { "M" }, solo { "S" };

    /** Called when the user changes any of them. */
    std::function<void()> onChange;

    /** Shows a channel's settings, without calling onChange. */
    void setValues (const ChannelSettings& settings)
    {
        volume.setValue (settings.volumeDb, juce::dontSendNotification);
        pan.setValue (settings.pan, juce::dontSendNotification);
        mute.setToggleState (settings.muted, juce::dontSendNotification);
        solo.setToggleState (settings.soloed, juce::dontSendNotification);
        updateTooltips();
    }

    /** Changes only what the controls stand for. */
    void writeTo (ChannelSettings& settings) const
    {
        settings.volumeDb = volume.getValue();
        settings.pan = pan.getValue();
        settings.muted = mute.getToggleState();
        settings.soloed = solo.getToggleState();
    }

private:
    void setUpSlider (juce::Slider& slider, juce::Slider::SliderStyle style, const juce::String& name,
                      double minimum, double maximum, double interval)
    {
        slider.setSliderStyle (style);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        slider.setRange (minimum, maximum, interval);
        slider.setValue (0.0, juce::dontSendNotification);
        slider.setDoubleClickReturnValue (true, 0.0);
        slider.setTitle (name);
        slider.setPopupDisplayEnabled (true, false, nullptr);   // shows the value while dragging
        slider.onValueChange = [this] { changed(); };
    }

    void setUpToggle (juce::TextButton& button, const juce::String& name, juce::Colour onColour)
    {
        button.setTitle (name);
        button.setTooltip (name);
        button.setClickingTogglesState (true);
        button.getProperties().set (Studio::Properties::onColour, static_cast<juce::int64> (onColour.getARGB()));
        button.onClick = [this] { changed(); };
    }

    void updateTooltips()
    {
        for (auto* slider : { &volume, &pan })
            slider->setTooltip (slider->getTitle() + ": " + slider->getTextFromValue (slider->getValue()));
    }

    void changed()
    {
        updateTooltips();

        if (onChange != nullptr)
            onChange();
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerControls)
};
