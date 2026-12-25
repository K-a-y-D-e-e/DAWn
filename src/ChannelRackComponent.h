#pragma once

#include <JuceHeader.h>
#include "BeatProject.h"
#include "MixerControls.h"
#include "TransportControls.h"

/** Channel strips for a beat, with step pads for the drums and small views of the notes.

    The mixer controls report changes through onChannelChange; the owner applies them.
*/
class ChannelRackComponent  : public juce::Component
{
public:
    explicit ChannelRackComponent (BeatPattern& patternToEdit)
        : pattern (&patternToEdit)
    {
        for (int channel = 0; channel < BeatProject::numChannels; ++channel)
            setUpStrip (channel);

        for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
            setUpPads (lane);

        refresh();
    }

    /** Edits another pattern from now on. It must outlive its use here. */
    void setPattern (BeatPattern& patternToEdit)
    {
        pattern = &patternToEdit;
        refresh();
    }

    /** Height of the panel with rows of the given height. */
    static constexpr int getHeightForLaneHeight (int laneHeight)
    {
        return Studio::Metrics::panelHeaderHeight
                 + BeatProject::numChannels * laneHeight
                 + 2 * Studio::Metrics::gap;
    }

    std::function<void (int lane)> onLoadSample;
    std::function<void (int lane)> onLaneSelected;
    std::function<void (int channel)> onNotesClicked;
    std::function<void()> onPatternChange;
    std::function<void (int channel, const MixerControls&)> onChannelChange;

    /** Shows a lane's sample, or "No sample" for an empty File. */
    void setSample (int lane, const juce::File& file, bool isMissing = false)
    {
        const bool isEmpty = file == juce::File();
        auto& label = strip (lane).sampleLabel;
        label.setText (isEmpty ? (lane == BeatProject::melodyChannel ? "Sine synth" : lane == BeatProject::pianoChannel ? "Grand piano" : lane == BeatProject::leadChannel ? "Bell synth" : "No sample") : (isMissing ? "Missing: " : "") + file.getFileName(),
                       juce::dontSendNotification);
        label.setTooltip (file.getFullPathName());
        label.setColour (juce::Label::textColourId, isEmpty ? Studio::Colours::textMuted
                                                            : (isMissing ? Studio::Colours::error : Studio::Colours::text));
    }

    /** Shows the plugin that plays a channel's notes instead of its sample, or none for an empty name. */
    void setInstrumentPlugin (int channel, const juce::String& pluginName)
    {
        auto& s = strip (channel);
        s.pluginLabel.setText (pluginName, juce::dontSendNotification);
        s.pluginLabel.setTooltip (pluginName + " plays the notes. It can be changed in the mixer.");
        s.pluginLabel.setVisible (pluginName.isNotEmpty());
        s.sampleLabel.setVisible (pluginName.isEmpty());
    }

    /** Shows a channel's mixer settings, without calling onChannelChange. The sample is separate. */
    void setMixer (int channel, const ChannelSettings& settings)    { strip (channel).controls->setValues (settings); }

    /** Updates the pads and the views of the notes after they have been changed elsewhere. */
    void refresh()
    {
        for (int channel = BeatProject::melodyChannel; channel < BeatProject::numChannels; ++channel)
            repaint (rowBounds (channel));

        for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
        {
            for (int step = 0; step < DrumPattern::numSteps; ++step)
            {
                const auto& s = pattern->drums.getStep (lane, step);
                auto& pad = padAt (lane, step);
                pad.setToggleState (s.enabled, juce::dontSendNotification);

                if (pad.getProperties().set (Studio::Properties::velocity, s.velocity))
                    pad.repaint();
            }
        }
    }

    /** Marks the drum lane shown in the step editor. */
    void selectLane (int lane)
    {
        for (int i = 0; i < DrumPattern::numLanes; ++i)
            strip (i).name.setColour (juce::Label::textColourId, i == lane ? Studio::Colours::accent
                                                                           : Studio::Colours::text);

        if (onLaneSelected) onLaneSelected (lane);
    }

    /** The horizontal extent of a step's pads. */
    juce::Range<int> getStepColumn (int step) const
    {
        const auto bounds = pads[static_cast<size_t> (step)].getBounds();
        return { bounds.getX(), bounds.getRight() };
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
            if (rowBounds (lane).contains (event.getPosition()))
                selectLane (lane);

        for (int channel = BeatProject::melodyChannel; channel < BeatProject::numChannels; ++channel)
            if (rowBounds (channel).contains (event.getPosition()) && onNotesClicked)
                onNotesClicked (channel);
    }

    /** Highlights the step playing in one lane, or none for -1. Repaints only on change. */
    void setPlayheadStep (int lane, int step)
    {
        auto& current = playheadSteps[static_cast<size_t> (lane)];

        if (current == step)
            return;

        for (const auto& [index, isPlayhead] : { std::pair (current, false), std::pair (step, true) })
        {
            if (index >= 0)
            {
                auto& pad = padAt (lane, index);
                pad.getProperties().set (Studio::Properties::playhead, isPlayhead);
                pad.repaint();
            }
        }

        current = step;
    }

    void paint (juce::Graphics& g) override
    {
        namespace C = Studio::Colours;
        namespace M = Studio::Metrics;

        Studio::drawPanel (g, getLocalBounds(), "CHANNEL RACK");

        for (int lane = 0; lane < BeatProject::numChannels; ++lane)
        {
            const auto row = rowBounds (lane);

            g.setColour (C::lane (lane));
            g.fillRoundedRectangle (row.withWidth (3).reduced (0, 6).toFloat(), 1.5f);

            g.setColour (C::divider);
            g.fillRect (row.getX(), row.getBottom() - 1, row.getWidth(), 1);
        }

        // Divisions after steps 4, 8, 12 and 16.
        for (int step = 3; step < DrumPattern::numSteps; step += 4)
        {
            const int x = padAt (0, step).getRight() + (M::padGap + M::beatGap) / 2;
            const int top = rowBounds (0).getY();

            g.setColour (C::divider);
            g.fillRect (x, top, 1, DrumPattern::numLanes * rowBounds (0).getHeight());
            g.setColour (C::bevel);
            g.fillRect (x + 1, top, 1, DrumPattern::numLanes * rowBounds (0).getHeight());
        }

        for (int channel = BeatProject::melodyChannel; channel < BeatProject::numChannels; ++channel)
            paintNotes (g, channel);
    }

    void resized() override
    {
        namespace M = Studio::Metrics;

        for (int lane = 0; lane < BeatProject::numChannels; ++lane)
        {
            auto row = rowBounds (lane);
            auto& s = strip (lane);

            row.removeFromLeft (M::padding + M::gap);   // accent strip
            s.name.setBounds (row.removeFromLeft (72));

            const auto toggle = [&row] { return row.removeFromLeft (M::toggleSize)
                                                   .withSizeKeepingCentre (M::toggleSize, M::toggleSize); };
            s.controls->mute.setBounds (toggle());
            row.removeFromLeft (2);
            s.controls->solo.setBounds (toggle());
            row.removeFromLeft (M::padding);

            s.load->setBounds (row.removeFromLeft (26).withSizeKeepingCentre (26, 24));
            s.sampleLabel.setBounds (row.removeFromLeft (juce::jlimit (90, 160, getWidth() / 9)));
            s.pluginLabel.setBounds (s.sampleLabel.getBounds());
            row.removeFromLeft (M::gap);

            s.controls->volume.setBounds (row.removeFromLeft (M::knobSize)
                                   .withSizeKeepingCentre (M::knobSize, M::knobSize));
            row.removeFromLeft (M::gap);
            s.controls->pan.setBounds (row.removeFromLeft (M::knobSize)
                                .withSizeKeepingCentre (M::knobSize, M::knobSize));
            row.removeFromLeft (M::sectionGap);
            row.removeFromRight (M::padding);

            if (BeatProject::playsNotes (lane))
                continue;

            // Pads share the remaining width, with a wider gap between beats.
            const int padsWidth = row.getWidth() - 3 * M::beatGap;
            const int left = row.getX();

            for (int step = 0; step < DrumPattern::numSteps; ++step)
            {
                const int x0 = left + step * padsWidth / DrumPattern::numSteps + (step / 4) * M::beatGap;
                const int x1 = left + (step + 1) * padsWidth / DrumPattern::numSteps + (step / 4) * M::beatGap;

                padAt (lane, step).setBounds (juce::Rectangle<int> (x0, row.getY(), x1 - x0 - M::padGap, row.getHeight())
                                                  .withSizeKeepingCentre (x1 - x0 - M::padGap,
                                                                          juce::jmin (M::padMaxHeight, row.getHeight() - 10)));
            }
        }
    }

private:
    struct Strip
    {
        juce::Label name, sampleLabel, pluginLabel;
        std::unique_ptr<IconButton> load;
        std::unique_ptr<MixerControls> controls;
    };

    void paintNotes (juce::Graphics& g, int channel)
    {
        const auto& notes = pattern->getNotes (channel);
        const auto area = rowBounds (channel)
                              .withLeft (padAt (0, 0).getX())
                              .withRight (padAt (0, DrumPattern::numSteps - 1).getRight())
                              .reduced (0, 5).toFloat();
        Studio::drawSurface (g, area, Studio::Colours::canvas);

        const int loopTicks = pattern->getLengthTicks();
        int lowest = 127, highest = 0;

        for (const auto& note : notes)
        {
            if (note.startTick < loopTicks)
            {
                lowest = juce::jmin (lowest, note.note);
                highest = juce::jmax (highest, note.note);
            }
        }

        // At least an octave high, so that small steps look small.
        const int spare = juce::jmax (0, 12 - (highest - lowest));
        const auto inner = area.reduced (3.0f);
        const float noteHeight = inner.getHeight() / static_cast<float> (highest - lowest + spare + 1);
        g.setColour (Studio::Colours::lane (channel));

        for (const auto& note : notes)
        {
            if (note.startTick < loopTicks)
            {
                const auto toX = [&] (int tick) { return inner.getX() + inner.getWidth() * static_cast<float> (tick) / static_cast<float> (loopTicks); };
                const float left = toX (note.startTick), right = toX (juce::jmin (note.getEndTick(), loopTicks));
                g.fillRect (left, inner.getY() + noteHeight * (static_cast<float> (highest - note.note) + static_cast<float> (spare) * 0.5f),
                            juce::jmax (2.0f, right - left - 1.0f), juce::jmax (2.0f, noteHeight));
            }
        }
    }

    void setUpStrip (int lane)
    {
        auto& s = strips[static_cast<size_t> (lane)];
        const juce::String laneName (BeatProject::getChannelName (lane));

        s.name.setText (laneName, juce::dontSendNotification);
        s.name.setFont (Studio::Fonts::heading());
        s.name.setInterceptsMouseClicks (false, false);   // a click selects the lane
        addAndMakeVisible (s.name);

        s.controls = std::make_unique<MixerControls> (laneName, juce::Slider::RotaryHorizontalVerticalDrag);
        s.controls->onChange = [this, lane] { if (onChannelChange) onChannelChange (lane, *strip (lane).controls); };
        addAndMakeVisible (s.controls->mute);
        addAndMakeVisible (s.controls->solo);

        s.load = std::make_unique<IconButton> ("Load sample for " + laneName, Studio::Icon::folder);

        if (lane == BeatProject::melodyChannel)
            s.load->setTooltip ("Load an 808 or other sample to play the notes. It sounds at its own pitch on C3.");
        else if (lane == BeatProject::pianoChannel)
            s.load->setTooltip ("Load a sample to play the notes instead of the grand piano. It sounds at its own pitch on C5.");
        else if (lane == BeatProject::leadChannel)
            s.load->setTooltip ("Load a sample to play the notes. It sounds at its own pitch on C5.");

        s.load->onClick = [this, lane] { if (onLoadSample) onLoadSample (lane); };
        addAndMakeVisible (*s.load);

        s.sampleLabel.setFont (Studio::Fonts::small());
        setSample (lane, {});
        addAndMakeVisible (s.sampleLabel);
        s.pluginLabel.setFont (Studio::Fonts::small());
        addChildComponent (s.pluginLabel);

        addAndMakeVisible (s.controls->volume);
        addAndMakeVisible (s.controls->pan);
    }

    void setUpPads (int lane)
    {
        const auto laneName = BeatProject::getChannelName (lane);

        for (int step = 0; step < DrumPattern::numSteps; ++step)
        {
            auto& pad = padAt (lane, step);

            pad.setTitle (laneName + " step " + juce::String (step + 1));
            pad.getProperties().set (Studio::Properties::stepBeat, step / 4);
            pad.setClickingTogglesState (true);
            pad.onClick = [this, lane, step]
            {
                pattern->drums.setEnabled (lane, step, padAt (lane, step).getToggleState());
                refresh();
                selectLane (lane);
                if (onPatternChange) onPatternChange();
            };

            addAndMakeVisible (pad);
        }
    }

    juce::Rectangle<int> rowBounds (int lane) const
    {
        namespace M = Studio::Metrics;

        const auto body = getLocalBounds().withTrimmedTop (M::panelHeaderHeight + M::gap).withTrimmedBottom (M::gap);
        const int height = juce::jlimit (M::laneMinHeight, M::laneMaxHeight, body.getHeight() / BeatProject::numChannels);
        return { 0, body.getY() + lane * height, getWidth(), height };
    }

    Strip& strip (int lane)    { return strips[static_cast<size_t> (lane)]; }

    juce::TextButton& padAt (int lane, int step)
    {
        return pads[static_cast<size_t> (lane * DrumPattern::numSteps + step)];
    }

    BeatPattern* pattern;
    std::array<Strip, BeatProject::numChannels> strips;
    std::array<juce::TextButton, DrumPattern::numLanes * DrumPattern::numSteps> pads;
    std::array<int, DrumPattern::numLanes> playheadSteps { -1, -1, -1, -1 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChannelRackComponent)
};
