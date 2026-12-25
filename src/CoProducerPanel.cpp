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

    generateButton.onClick = [this] { generate(); };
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

    referenceTitle.setFont (Studio::Fonts::heading());
    referenceDetails.setFont (Studio::Fonts::body());
    referenceDetails.setColour (juce::Label::textColourId, C::textMuted);
    referenceDetails.setJustificationType (juce::Justification::topLeft);
    referenceTitle.setText ("Reference track", juce::dontSendNotification);
    referenceDetails.setText ("Find the tempo, key, chords and drum groove of a WAV, MP3, FLAC or OGG file. It is analyzed on this computer.",
                              juce::dontSendNotification);
    analyzeButton.onClick = [this] { chooseReference(); };
    useReferenceButton.setTooltip ("Put the tempo, key and chords into the description. The built-in co-producer follows the tempo and key, and Claude all of it.");
    useReferenceButton.onClick = [this] { useReferenceInPrompt(); };
    addGrooveButton.setTooltip ("Add the typical drum bar of the track as a new pattern");
    addGrooveButton.onClick = [this]
    {
        GeneratedBeat groove;
        groove.name = "Groove";
        groove.patterns = { { "Groove", reference->groove, {} } };
        onAdd (groove);
    };

    for (auto* child : std::initializer_list<juce::Component*> { &referenceTitle, &referenceDetails, &analyzeButton })
        addAndMakeVisible (child);

    addChildComponent (useReferenceButton);
    addChildComponent (addGrooveButton);
    updateControls();
}

/** Makes the button cancel the request that has just been sent. */
void CoProducerPanel::start (juce::TextButton& button, const juce::String& newActivity)
{
    cancelButton = &button;
    activity = newActivity;
    startTime = juce::Time::getMillisecondCounter();
    startTimer (250);
    timerCallback();
    updateControls();
}

bool CoProducerPanel::cancelRequest()
{
    if (! client.isBusy())
        return false;

    client.cancel();
    stopTimer();
    showMessage ("Cancelled", false);
    updateControls();
    return true;
}

void CoProducerPanel::chooseReference()
{
    if (cancelRequest())
        return;

    chooser = std::make_unique<juce::FileChooser> ("Choose a reference track", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   "*.wav;*.mp3;*.flac;*.ogg");

    // The chooser is a member, so destroying this component cancels the callback.
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
    {
        if (const auto file = fc.getResult(); file != juce::File())
            analyze (file);
    });
}

void CoProducerPanel::analyze (const juce::File& file)
{
    client.requestAnalysis (file, [this, file] (const juce::Result& result, const ReferenceAnalysis& analysis) { analyzed (file, result, analysis); });
    start (analyzeButton, "Analyzing " + file.getFileName());
}

void CoProducerPanel::analyzed (const juce::File& file, const juce::Result& result, const ReferenceAnalysis& analysis)
{
    stopTimer();

    if (result.failed())
    {
        showMessage (result.getErrorMessage(), true);
    }
    else
    {
        reference = analysis;
        showMessage (analysis.isTempoSteady ? juce::String() : "The tempo of this track is not steady, so check what was found.", false);
        referenceTitle.setText (file.getFileName(), juce::dontSendNotification);
        referenceDetails.setText (analysis.toDescription() + (analysis.keys.size() > 1 ? "\nThe key could also be " + analysis.keys[1] + "." : juce::String()),
                                  juce::dontSendNotification);
    }

    updateControls();
}

void CoProducerPanel::useReferenceInPrompt()
{
    auto text = prompt.getText().trim();
    const auto addition = reference->toDescription();

    // The one from an earlier track is replaced.
    if (referenceInPrompt.isNotEmpty() && text.contains (referenceInPrompt))
        text = text.replace (referenceInPrompt, addition);
    else
        text << (text.isEmpty() ? "" : ", ") << addition;

    referenceInPrompt = addition;
    prompt.setText (text);
}

void CoProducerPanel::generate()
{
    if (cancelRequest())
        return;

    const auto text = prompt.getText().trim();

    if (text.isEmpty())
        return;

    client.requestBeat (text, engineIds[engine.getSelectedItemIndex()],
                        [this] (const juce::Result& result, const GeneratedBeat& newBeat) { finished (result, newBeat); });
    start (generateButton, "Creating a beat");
}

void CoProducerPanel::timerCallback()
{
    const auto seconds = (juce::Time::getMillisecondCounter() - startTime) / 1000;
    showMessage (activity + "... " + juce::String (seconds) + " s", false);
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
    const bool isCreating = client.isBusy() && cancelButton == &generateButton, isAnalyzing = client.isBusy() && cancelButton == &analyzeButton;
    generateButton.setButtonText (isCreating ? "Cancel" : "Create Beat");
    generateButton.setEnabled (isCreating || (! client.isBusy() && prompt.getText().trim().isNotEmpty()));
    analyzeButton.setButtonText (isAnalyzing ? "Cancel" : "Choose a Track...");
    analyzeButton.setEnabled (isAnalyzing || ! client.isBusy());
    useReferenceButton.setVisible (reference.has_value());
    addGrooveButton.setVisible (reference.has_value());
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
    const auto area = getLocalBounds().withTrimmedTop (M::panelHeaderHeight).reduced (M::sectionGap).removeFromRight ((getWidth() - 3 * M::sectionGap) / 2);
    return area.withHeight (juce::jmin (area.getHeight(), 170));
}

juce::Rectangle<int> CoProducerPanel::getReferenceArea() const
{
    return getLocalBounds().reduced (M::sectionGap, 0).withTop (getResultArea().getBottom() + M::sectionGap).withHeight (84);
}

void CoProducerPanel::paint (juce::Graphics& g)
{
    Studio::drawPanel (g, getLocalBounds(), "CO-PRODUCER");
    Studio::drawSurface (g, getResultArea().toFloat(), C::raised);
    Studio::drawSurface (g, getReferenceArea().toFloat(), C::raised);

    if (! beat)
    {
        g.setColour (C::textMuted);
        g.setFont (Studio::Fonts::body());
        g.drawFittedText ("Your beat appears here. You get drum patterns, an 808 line and an arrangement that you can edit. "
                          "It plays with your own samples.",
                          getResultArea().reduced (M::sectionGap), juce::Justification::centred, 4, 1.0f);
    }
}

void CoProducerPanel::resized()
{
    auto area = getLocalBounds().withTrimmedTop (M::panelHeaderHeight).reduced (M::sectionGap)
                                .removeFromLeft ((getWidth() - 3 * M::sectionGap) / 2);
    prompt.setBounds (area.removeFromTop (80));
    area.removeFromTop (M::padding);
    auto row = area.removeFromTop (M::controlHeight);
    generateButton.setBounds (row.removeFromRight (110));
    row.removeFromRight (M::sectionGap);
    engineLabel.setBounds (row.removeFromLeft (52));
    engine.setBounds (row.removeFromLeft (230));
    area.removeFromTop (M::padding);
    message.setBounds (area.removeFromTop (46));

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

    auto referenceArea = getReferenceArea().reduced (M::sectionGap, M::padding);
    referenceTitle.setBounds (referenceArea.removeFromTop (22));
    referenceArea.removeFromTop (2);
    const auto addButtonBounds = [&referenceArea] (juce::Component& button, int width)
    {
        button.setBounds (referenceArea.removeFromRight (width).withHeight (M::controlHeight));
        referenceArea.removeFromRight (M::padding);
    };
    addButtonBounds (analyzeButton, 130);
    addButtonBounds (addGrooveButton, 100);
    addButtonBounds (useReferenceButton, 140);
    referenceDetails.setBounds (referenceArea);
}
