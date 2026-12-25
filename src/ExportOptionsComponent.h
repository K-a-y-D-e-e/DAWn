#pragma once

#include <JuceHeader.h>
#include "BeatExporter.h"
#include "StudioLookAndFeel.h"

/** The choices offered before an export. Shown in a call-out box. */
class ExportOptionsComponent  : public juce::Component
{
public:
    /** The song is only offered if there is one. */
    ExportOptionsComponent (const ExportOptions& initial, const juce::String& patternName, bool hasSong,
                            std::function<void (const ExportOptions&)> onExport)
    {
        if (hasSong)
            length.addItem ("Whole song", wholeSongId);

        for (const int repeats : { 1, 2, 4, 8, 16, 32 })
            length.addItem (patternName + (repeats == 1 ? " once" : " x " + juce::String (repeats)), repeats);

        for (const int rate : { 44100, 48000, 96000 })
            sampleRate.addItem (juce::String (rate / 1000.0, 1) + " kHz, 24-bit", rate);

        length.setSelectedId (hasSong && initial.wholeSong ? wholeSongId : initial.repeats, juce::dontSendNotification);
        length.setTitle ("Length");
        sampleRate.setSelectedId (juce::roundToInt (initial.sampleRate), juce::dontSendNotification);
        sampleRate.setTitle ("Sample rate");
        tails.setToggleState (initial.letTailsRingOut, juce::dontSendNotification);
        tails.setTooltip ("Turn off to cut the file exactly at the bar line, so it can be looped");
        stems.setToggleState (initial.includeStems, juce::dontSendNotification);
        stems.setTooltip ("Adds one WAV for each channel that can be heard, next to the master");

        exportButton.onClick = [this, initial, onExport = std::move (onExport)]
        {
            auto options = initial;
            options.wholeSong = length.getSelectedId() == wholeSongId;

            if (! options.wholeSong)
                options.repeats = length.getSelectedId();

            options.sampleRate = sampleRate.getSelectedId();
            options.letTailsRingOut = tails.getToggleState();
            options.includeStems = stems.getToggleState();

            if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                box->dismiss();   // deletes this component later, not now

            onExport (options);
        };

        for (auto* child : std::initializer_list<juce::Component*> { &length, &sampleRate, &tails, &stems, &exportButton })
            addAndMakeVisible (child);

        setSize (230, 5 * Studio::Metrics::controlHeight + 6 * Studio::Metrics::padding);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (Studio::Metrics::padding);

        for (auto* child : getChildren())
        {
            child->setBounds (area.removeFromTop (Studio::Metrics::controlHeight));
            area.removeFromTop (Studio::Metrics::padding);
        }
    }

private:
    static constexpr int wholeSongId = 1000;

    juce::ComboBox length, sampleRate;
    juce::ToggleButton tails { "Let the last hits ring out" }, stems { "Also export stems" };
    juce::TextButton exportButton { "Choose File and Export..." };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ExportOptionsComponent)
};
