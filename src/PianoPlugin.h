#pragma once

#include <JuceHeader.h>

/** The recordings of the grand piano, in memory. They never change once loaded, so the audio
    thread can read them while the message thread shares them between Edits.
*/
class PianoSamples
{
public:
    /** Loads the piano that comes with the app, or returns the one that is in memory already.
        Null if its files are missing or damaged. This takes a moment the first time.
    */
    static std::shared_ptr<const PianoSamples> load();

    struct Recording
    {
        std::vector<juce::int16> audio;    // left and right, interleaved
        int numFrames = 0;
        double sampleRate = 48000.0;
        int note = 0;                      // the key that was recorded
    };

    /** How loud a key was struck in each set of recordings, as a MIDI velocity. */
    static constexpr std::array<int, 4> layerVelocities { 40, 60, 92, 116 };

    static constexpr int lowestNote = 21, highestNote = 108, notesApart = 3;
    static constexpr int numRecordedNotes = (highestNote - lowestNote) / notesApart + 1;

    /** The recording that is closest to a note and velocity. */
    const Recording& find (int note, int velocity, int& layer) const;

private:
    std::array<std::array<Recording, numRecordedNotes>, layerVelocities.size()> recordings;
};

/** The built-in instrument of the piano channel: a sampled grand piano.

    Everything it needs while playing is allocated beforehand, and it takes no locks.
*/
class PianoPlugin  : public tracktion::Plugin
{
public:
    static constexpr auto xmlTypeName = "aiDrivenDawPiano";

    /** How long a note can sound after its key is released. */
    static constexpr double releaseSeconds = 0.75;

    static const char* getPluginName()    { return "Grand Piano"; }

    explicit PianoPlugin (tracktion::PluginCreationInfo);
    ~PianoPlugin() override;

    /** Call this before the plugin is added to a track. It is silent without samples. */
    void setSamples (std::shared_ptr<const PianoSamples>);

    juce::String getName() const override                    { return getPluginName(); }
    juce::String getPluginType() override                    { return xmlTypeName; }
    juce::String getShortName (int) override                 { return getPluginName(); }
    juce::String getSelectableDescription() override         { return getPluginName(); }
    bool isSynth() override                                  { return true; }
    bool takesMidiInput() override                           { return true; }
    bool takesAudioInput() override                          { return true; }
    bool producesAudioWhenNoAudioInput() override            { return true; }
    int getNumOutputChannelsGivenInputs (int) override       { return 2; }
    BusLayout getBusses() const override                     { return BusLayout::singleStereoInOut(); }

    void initialise (const tracktion::PluginInitialisationInfo&) override;
    void deinitialise() override {}
    void applyToBuffer (const tracktion::PluginRenderContext&) override;

private:
    struct Voice
    {
        const PianoSamples::Recording* recording = nullptr;    // null for a free voice
        int note = 0;
        juce::uint32 order = 0;       // higher for voices that started later
        bool isHeld = false;
        float gain = 0.0f;
        float damping = 1.0f;         // falls towards 0 once released
        double position = 0.0;        // in the recording
        double increment = 0.0;       // for each output sample
    };

    void handleMidi (const juce::MidiMessage&);
    void startNote (int note, int velocity);
    void releaseNotes (int note);     // all of them for -1
    void render (juce::AudioBuffer<float>&, int start, int numSamples);
    void renderVoice (Voice&, juce::AudioBuffer<float>&, int start, int numSamples) const;

    std::shared_ptr<const PianoSamples> samples;
    std::array<Voice, 64> voices;
    juce::uint32 numStarted = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PianoPlugin)
};
