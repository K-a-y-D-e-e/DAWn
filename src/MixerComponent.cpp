#include "MixerComponent.h"

namespace C = Studio::Colours;
namespace M = Studio::Metrics;

LevelMeterComponent::LevelMeterComponent()
{
    setTooltip ("Peak level. The red light means it was too loud and distorted. Click to reset it.");
}

float LevelMeterComponent::dbToY (float db) const
{
    const auto area = getLocalBounds().toFloat().withTrimmedTop (8.0f).reduced (1.0f);
    return juce::jmap (juce::jlimit (minDb, maxDb, db), minDb, maxDb, area.getBottom(), area.getY());
}

void LevelMeterComponent::setLevel (LevelReading level)
{
    constexpr float fallDb = 1.2f;    // for each call, which is about 36 dB a second at 30 Hz

    const std::array<float, 2> peaks { level.leftDb, level.rightDb };
    const auto before = shown;
    const bool wasClipped = clipped;

    for (size_t i = 0; i < shown.size(); ++i)
    {
        shown[i] = juce::jmax (minDb, shown[i] - fallDb, juce::jmin (peaks[i], maxDb));
        clipped = clipped || peaks[i] > 0.0f;
    }

    if (shown != before || clipped != wasClipped)
        repaint();
}

void LevelMeterComponent::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.setColour (clipped ? C::error : C::canvas);
    g.fillRect (bounds.removeFromTop (6.0f).reduced (1.0f, 0.0f));
    bounds.removeFromTop (2.0f);
    g.setColour (C::canvas);
    g.fillRect (bounds);

    const auto inner = bounds.reduced (1.0f);
    const float width = (inner.getWidth() - 1.0f) * 0.5f;

    for (size_t i = 0; i < shown.size(); ++i)
    {
        const auto bar = inner.withWidth (width).translated (static_cast<float> (i) * (width + 1.0f), 0.0f);

        // Green, then amber from -12 dB, then red above full scale.
        for (const auto& [from, to, colour] : { std::tuple (minDb, -12.0f, C::ready), std::tuple (-12.0f, 0.0f, C::accent),
                                                std::tuple (0.0f, maxDb, C::error) })
        {
            if (shown[i] > from)
            {
                g.setColour (colour);
                g.fillRect (bar.withTop (dbToY (juce::jmin (shown[i], to))).withBottom (dbToY (from)));
            }
        }
    }
}

void LevelMeterComponent::mouseDown (const juce::MouseEvent&)
{
    clipped = false;
    repaint();
}

//==============================================================================
MixerComponent::MixerComponent()
{
    for (int channel = 0; channel < BeatProject::numChannels; ++channel)
    {
        auto& strip = strips[static_cast<size_t> (channel)];
        strip = std::make_unique<Strip> (BeatProject::getChannelName (channel));

        strip->controls.onChange = [this, channel]
        {
            const auto& s = *strips[static_cast<size_t> (channel)];
            strips[static_cast<size_t> (channel)]->value.setText (toText (s.controls.volume.getValue()), juce::dontSendNotification);

            if (onChannelChange != nullptr)
                onChannelChange (channel, s.controls);
        };

        setUpValueLabel (strip->value);

        for (auto* child : std::initializer_list<juce::Component*> { &strip->controls.volume, &strip->controls.pan,
                                                                     &strip->controls.mute, &strip->controls.solo, &strip->meter })
            addAndMakeVisible (child);
    }

    masterVolume.setSliderStyle (juce::Slider::LinearVertical);
    masterVolume.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    masterVolume.setRange (ChannelSettings::minVolumeDb, ChannelSettings::maxVolumeDb, 0.1);
    masterVolume.setSkewFactorFromMidPoint (-12.0);
    masterVolume.setDoubleClickReturnValue (true, BeatProject::defaultMasterVolumeDb);
    masterVolume.setTitle ("Master volume");
    masterVolume.setTooltip ("Master volume. Exports use it too. Double-click to reset.");
    masterVolume.onValueChange = [this]
    {
        masterValue.setText (toText (masterVolume.getValue()), juce::dontSendNotification);

        if (onMasterVolumeChange != nullptr)
            onMasterVolumeChange (masterVolume.getValue());
    };
    addAndMakeVisible (masterVolume);
    addAndMakeVisible (masterMeter);
    setUpValueLabel (masterValue);

    for (int channel = 0; channel < BeatProject::numChannels; ++channel)
        setChannel (channel, {});

    setMasterVolumeDb (BeatProject::defaultMasterVolumeDb);

    for (auto* child : getChildren())
        child->addMouseListener (this, false);    // so that using a control selects its strip
}

void MixerComponent::setUpValueLabel (juce::Label& label)
{
    label.setFont (Studio::Fonts::small());
    label.setJustificationType (juce::Justification::centred);
    label.setColour (juce::Label::textColourId, C::textMuted);
    addAndMakeVisible (label);
}

void MixerComponent::setChannel (int channel, const ChannelSettings& settings)
{
    auto& strip = *strips[static_cast<size_t> (channel)];
    strip.controls.setValues (settings);
    strip.value.setText (toText (settings.volumeDb), juce::dontSendNotification);
}

void MixerComponent::setMasterVolumeDb (double volumeDb)
{
    masterVolume.setValue (volumeDb, juce::dontSendNotification);
    masterValue.setText (toText (volumeDb), juce::dontSendNotification);
}

juce::Rectangle<int> MixerComponent::getStripBounds (int index) const
{
    // The master stands apart from the channels.
    const int x = M::padding + index * (stripWidth + M::gap) + (index == BeatProject::numChannels ? M::sectionGap : 0);
    return { x, M::panelHeaderHeight + M::padding, stripWidth, getHeight() - M::panelHeaderHeight - 2 * M::padding };
}

juce::Rectangle<int> MixerComponent::getSpareBounds() const
{
    const auto master = getStripBounds (BeatProject::numChannels);
    return master.withLeft (master.getRight() + M::sectionGap).withRight (getWidth() - M::padding);
}

void MixerComponent::selectChannel (int channel)
{
    if (std::exchange (selected, channel) == channel)
        return;

    repaint();

    if (onChannelSelected != nullptr)
        onChannelSelected (channel);
}

void MixerComponent::mouseDown (const juce::MouseEvent& e)
{
    // Clicks on the controls of a strip arrive here too.
    const auto position = e.getEventRelativeTo (this).getPosition();

    for (int index = 0; index <= BeatProject::numChannels; ++index)
        if (getStripBounds (index).contains (position))
            selectChannel (index);
}

void MixerComponent::paint (juce::Graphics& g)
{
    Studio::drawPanel (g, getLocalBounds(), "MIXER");

    for (int index = 0; index <= BeatProject::numChannels; ++index)
    {
        const bool isMaster = index == BeatProject::numChannels;
        const auto bounds = getStripBounds (index);
        Studio::drawSurface (g, bounds.toFloat(), index == selected ? C::padBeatA : C::raised);

        g.setColour (isMaster ? C::accent : C::lane (index));
        g.fillRect (bounds.reduced (M::gap, 0).removeFromTop (3));
        g.setColour (C::text);
        g.setFont (Studio::Fonts::heading());
        g.drawText (isMaster ? juce::String ("Master") : BeatProject::getChannelName (index),
                    bounds.withTrimmedTop (4).withHeight (22), juce::Justification::centred, true);
    }
}

void MixerComponent::resized()
{
    const auto layOutFader = [] (juce::Rectangle<int> area, juce::Slider& volume, LevelMeterComponent& meter, juce::Label& value)
    {
        value.setBounds (area.removeFromBottom (18));
        area.removeFromBottom (M::gap);
        area = area.withSizeKeepingCentre (62, area.getHeight());
        meter.setBounds (area.removeFromRight (18));
        volume.setBounds (area.withTrimmedRight (M::gap));
    };

    for (int channel = 0; channel < BeatProject::numChannels; ++channel)
    {
        auto& strip = *strips[static_cast<size_t> (channel)];
        auto area = getStripBounds (channel).reduced (M::padding, 0).withTrimmedTop (28);

        strip.controls.pan.setBounds (area.removeFromTop (M::knobSize).withSizeKeepingCentre (M::knobSize, M::knobSize));
        area.removeFromTop (M::gap);

        auto toggles = area.removeFromTop (M::toggleSize).withSizeKeepingCentre (2 * M::toggleSize + M::gap, M::toggleSize);
        strip.controls.mute.setBounds (toggles.removeFromLeft (M::toggleSize));
        strip.controls.solo.setBounds (toggles.removeFromRight (M::toggleSize));
        area.removeFromTop (M::gap);

        layOutFader (area, strip.controls.volume, strip.meter, strip.value);
    }

    // In line with the channels' faders.
    const auto master = getStripBounds (BeatProject::numChannels).reduced (M::padding, 0);
    layOutFader (master.withTop (strips[0]->meter.getY()), masterVolume, masterMeter, masterValue);
}
