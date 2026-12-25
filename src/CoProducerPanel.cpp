#include "CoProducerPanel.h"

namespace C = Studio::Colours;
namespace M = Studio::Metrics;

namespace
{
    // In the order of the combo box, whose ids start at 1.
    constexpr const char* engineIds[] { "builtin", "claude" };
    constexpr int maxPromptLength = 2000;    // as in SPEC.md
}

CoProducerPanel::CoProducerPanel()
{
    prompt.setMultiLine (true);
    prompt.setReturnKeyStartsNewLine (false);
    prompt.setInputRestrictions (maxPromptLength);
    prompt.setFont (Studio::Fonts::body());
    prompt.setTitle ("Description of the beat");
    prompt.setTextToShowWhenEmpty ("Describe a beat, for example: dark drill in F# minor, 142 BPM", C::textMuted);
    prompt.onReturnKey = [this] { if (! client.isBusy()) generate(); };
    prompt.onTextChange = [this] { updateControls(); };
    addAndMakeVisible (prompt);

    engineLabel.setText ("Made by", juce::dontSendNotification);
    engineLabel.setFont (Studio::Fonts::small());
    engineLabel.setColour (juce::Label::textColourId, C::textMuted);
    addAndMakeVisible (engineLabel);

    engine.addItem ("Built-in (free, offline)", 1);
    engine.addItem ("Claude (your Anthropic account)", 2);
    engine.setSelectedId (1, juce::dontSendNotification);
    engine.setTitle ("Made by");
    engine.setTooltip ("The built-in co-producer knows genres, moods, tempo and key. Claude understands free text, "
                       "but each beat costs a small amount, and the description is sent to Anthropic.");
    addAndMakeVisible (engine);

    generateButton.onClick = [this]
    {
        if (client.isBusy())
        {
            client.cancel();
            stopTimer();
            showMessage ("Cancelled", false);
            updateControls();
        }
        else
        {
            generate();
        }
    };
    addAndMakeVisible (generateButton);

    message.setFont (Studio::Fonts::body());
    message.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (message);

    beatName.setFont (Studio::Fonts::title());
    beatDetails.setFont (Studio::Fonts::body());
    beatDetails.setColour (juce::Label::textColourId, C::textMuted);
    beatDetails.setJustificationType (juce::Justification::topLeft);

    previewButton.setTooltip ("Play this beat with your samples and mixer settings. Your project does not change.");
    previewButton.onClick = [this] { if (isPreviewing) onStopPreview(); else onPreview (*beat); };
    replaceButton.setTooltip ("Use these patterns, arrangement and tempo instead of yours. Samples, plugins and the mixer stay.");
    replaceButton.onClick = [this] { onReplace (*beat); };
    addButton.setTooltip ("Add these patterns to yours, and place them after the end of your song. Your tempo stays.");
    addButton.onClick = [this] { onAdd (*beat); };

    for (auto* child : std::initializer_list<juce::Component*> { &beatName, &beatDetails, &previewButton, &replaceButton, &addButton })
        addChildComponent (child);

    updateControls();
}

void CoProducerPanel::generate()
{
    const auto text = prompt.getText().trim();

    if (text.isEmpty())
        return;

    client.requestBeat (text, engineIds[engine.getSelectedItemIndex()],
                        [this] (const juce::Result& result, const GeneratedBeat& newBeat) { finished (result, newBeat); });
    startTime = juce::Time::getMillisecondCounter();
    startTimer (250);
    timerCallback();
    updateControls();
}

void CoProducerPanel::timerCallback()
{
    const auto seconds = (juce::Time::getMillisecondCounter() - startTime) / 1000;
    showMessage ("Creating a beat... " + juce::String (seconds) + " s", false);
}

void CoProducerPanel::finished (const juce::Result& result, const GeneratedBeat& newBeat)
{
    stopTimer();

    if (result.failed())
    {
        showMessage (result.getErrorMessage(), true);    // the last beat stays
    }
    else
    {
        if (isPreviewing)
            onStopPreview();

        beat = newBeat;
        showMessage ("Create again for another version.", false);

        int bars = 0;

        for (const auto& clip : beat->playlist)
            bars = juce::jmax (bars, clip.startBar + beat->patterns[static_cast<size_t> (clip.pattern)].getLengthTicks() / PlaylistClip::ticksPerBar);

        juce::StringArray names;

        for (const auto& pattern : beat->patterns)
            names.add (pattern.name);

        beatName.setText (beat->name, juce::dontSendNotification);
        beatDetails.setText (juce::String (beat->tempoBpm, 1).replace (".0", "") + " BPM, " + beat->key
                               + (bars > 0 ? ", " + juce::String (bars) + " bars" : juce::String()) + "\n" + names.joinIntoString (", "),
                             juce::dontSendNotification);
    }

    updateControls();
}

void CoProducerPanel::setPreviewing (bool shouldPreview)
{
    isPreviewing = shouldPreview;
    updateControls();
}

void CoProducerPanel::updateControls()
{
    generateButton.setButtonText (client.isBusy() ? "Cancel" : "Create Beat");
    generateButton.setEnabled (client.isBusy() || prompt.getText().trim().isNotEmpty());
    previewButton.setButtonText (isPreviewing ? "Stop" : "Listen");

    for (auto* child : std::initializer_list<juce::Component*> { &beatName, &beatDetails, &previewButton, &replaceButton, &addButton })
        child->setVisible (beat.has_value());

    repaint();
}

void CoProducerPanel::showMessage (const juce::String& text, bool isError)
{
    message.setColour (juce::Label::textColourId, isError ? C::error : C::textMuted);
    message.setText (text, juce::dontSendNotification);
}

juce::Rectangle<int> CoProducerPanel::getResultArea() const
{
    return getLocalBounds().withTrimmedTop (M::panelHeaderHeight).reduced (M::sectionGap).removeFromRight ((getWidth() - 3 * M::sectionGap) / 2);
}

void CoProducerPanel::paint (juce::Graphics& g)
{
    Studio::drawPanel (g, getLocalBounds(), "CO-PRODUCER");
    const auto area = getResultArea();
    Studio::drawSurface (g, area.withHeight (juce::jmin (area.getHeight(), 170)).toFloat(), C::raised);

    if (! beat)
    {
        g.setColour (C::textMuted);
        g.setFont (Studio::Fonts::body());
        g.drawFittedText ("Your beat appears here. You get drum patterns, an 808 line and an arrangement that you can edit. "
                          "It plays with your own samples.",
                          area.withHeight (juce::jmin (area.getHeight(), 170)).reduced (M::sectionGap), juce::Justification::centred, 4);
    }
}

void CoProducerPanel::resized()
{
    auto area = getLocalBounds().withTrimmedTop (M::panelHeaderHeight).reduced (M::sectionGap)
                                .removeFromLeft ((getWidth() - 3 * M::sectionGap) / 2);
    prompt.setBounds (area.removeFromTop (juce::jlimit (50, 96, area.getHeight() - 100)));
    area.removeFromTop (M::padding);
    auto row = area.removeFromTop (M::controlHeight);
    generateButton.setBounds (row.removeFromRight (110));
    row.removeFromRight (M::sectionGap);
    engineLabel.setBounds (row.removeFromLeft (52));
    engine.setBounds (row.removeFromLeft (230));
    area.removeFromTop (M::padding);
    message.setBounds (area.removeFromTop (54));

    auto result = getResultArea().reduced (M::sectionGap);
    beatName.setBounds (result.removeFromTop (24));
    beatDetails.setBounds (result.removeFromTop (60));
    result.removeFromTop (M::padding);
    auto buttons = result.removeFromTop (M::controlHeight);
    previewButton.setBounds (buttons.removeFromLeft (80));
    buttons.removeFromLeft (M::padding);
    replaceButton.setBounds (buttons.removeFromLeft (130));
    buttons.removeFromLeft (M::padding);
    addButton.setBounds (buttons.removeFromLeft (120));
}
