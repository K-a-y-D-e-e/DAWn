#pragma once

#include <JuceHeader.h>
#include "BeatProject.h"
#include "LevelReading.h"
#include "MixerControls.h"
#include "StudioLookAndFeel.h"

/** A stereo peak meter in decibels, with a light that stays on once the signal has clipped. */
class LevelMeterComponent  : public juce::Component,
                             public juce::SettableTooltipClient
{
public:
    LevelMeterComponent();

    /** Call this regularly with the peaks since the last call. The bars fall slowly. */
    void setLevel (LevelReading);

    bool hasClipped() const                       { return clipped; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    static constexpr float minDb = -60.0f, maxDb = 6.0f;

    float dbToY (float db) const;

    std::array<float, 2> shown { minDb, minDb };
    bool clipped = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LevelMeterComponent)
};

//==============================================================================
/** A strip with a fader and meter for each channel, and one for the master. */
class MixerComponent  : public juce::Component
{
public:
    MixerComponent();

    /** Shows a channel's settings, without calling onChannelChange. */
    void setChannel (int channel, const ChannelSettings&);
    void setMasterVolumeDb (double);

    void setChannelLevel (int channel, LevelReading level)    { strips[static_cast<size_t> (channel)]->meter.setLevel (level); }
    void setMasterLevel (LevelReading level)                  { masterMeter.setLevel (level); }

    /** Called when the user moves a control. */
    std::function<void (int channel, const MixerControls&)> onChannelChange;
    std::function<void (double volumeDb)> onMasterVolumeChange;

    /** Called when a strip is clicked. The master comes after the last channel. */
    std::function<void (int channel)> onChannelSelected;
    void selectChannel (int channel);

    /** The empty space beside the strips. */
    juce::Rectangle<int> getSpareBounds() const;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    static constexpr int stripWidth = 104;

    struct Strip
    {
        explicit Strip (const juce::String& name) : controls (name, juce::Slider::LinearVertical) {}

        MixerControls controls;
        LevelMeterComponent meter;
        juce::Label value;
    };

    void setUpValueLabel (juce::Label&);
    static juce::String toText (double volumeDb)    { return juce::String (volumeDb, 1) + " dB"; }
    juce::Rectangle<int> getStripBounds (int index) const;

    std::array<std::unique_ptr<Strip>, BeatProject::numChannels> strips;
    juce::Slider masterVolume;
    LevelMeterComponent masterMeter;
    juce::Label masterValue;
    int selected = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerComponent)
};
