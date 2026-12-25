#pragma once

#include <JuceHeader.h>
#include "CoProducerClient.h"
#include "StudioLookAndFeel.h"

/** Turns a description into a beat, which can be heard and then taken into the project. It can
    also find the tempo, key, chords and groove of a reference track.
*/
class CoProducerPanel  : public juce::Component,
                         private juce::Timer
{
public:
    CoProducerPanel();

    std::function<void (const GeneratedBeat&)> onPreview;
    std::function<void()> onStopPreview;
    std::function<void (const GeneratedBeat&)> onReplace;    // take it instead of the project's patterns
    std::function<void (const GeneratedBeat&)> onAdd;        // or as well as them

    /** Call this when a preview starts or ends. */
    void setPreviewing (bool);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;    // counts the seconds of a request
    void generate();
    void finished (const juce::Result&, const GeneratedBeat&);
    void updateControls();
    void chooseReference();
    void analyze (const juce::File&);
    void analyzed (const juce::File&, const juce::Result&, const ReferenceAnalysis&);
    void useReferenceInPrompt();
    bool cancelRequest();    // true if there was one
    void start (juce::TextButton&, const juce::String& activity);
    void showMessage (const juce::String&, bool isError);
    juce::Rectangle<int> getResultArea() const;
    juce::Rectangle<int> getReferenceArea() const;

    CoProducerClient client;
    std::optional<GeneratedBeat> beat;
    bool isPreviewing = false;
    std::optional<ReferenceAnalysis> reference;
    juce::String referenceName, referenceInPrompt;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::TextButton* cancelButton = nullptr;    // the one that started the current request
    juce::String activity;
    juce::uint32 startTime = 0;

    juce::TextEditor prompt;
    juce::ComboBox engine;
    juce::Label engineLabel, message, beatName, beatDetails, referenceTitle, referenceDetails;
    juce::TextButton generateButton { "Create Beat" }, previewButton { "Listen" };
    juce::TextButton analyzeButton { "Choose a Track..." }, useReferenceButton { "Use in Description" }, addGrooveButton { "Add Groove" };
    juce::TextButton replaceButton { "Replace My Beat" }, addButton { "Add to My Beat" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CoProducerPanel)
};
