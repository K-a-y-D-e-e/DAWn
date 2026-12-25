#pragma once

#include <JuceHeader.h>

/** The built-in instrument of the channels that play notes: a sine bass, a bell, or a WAV
    file played at the pitch of each note. Unlike Tracktion's sampler, it follows the pitch wheel, for 808 glides.

    Everything it needs while playing is allocated beforehand, and it takes no locks.
*/
class BassPlugin  : public tracktion::Plugin
{
public:
    static constexpr auto xmlTypeName = "aiDrivenDawBass";

    /** The pitch wheel reaches this many semitones up and down. */
    static constexpr double bendRangeSemitones = 12.0;

    static const char* getPluginName()    { return "Bass"; }

    explicit BassPlugin (tracktion::PluginCreationInfo);
    ~BassPlugin() override;

    enum class Sound { bass, bell };

    /** What it plays without a file. Call this before the plugin is added to a track. */
    void setSound (Sound newSound)    { sound = newSound; }

    /** Plays a file from now on, at its own pitch on the given note. Call this before the
        plugin is added to a track. Returns false and stays silent if the file cannot be read.
    */
    bool loadSample (const juce::File&, int rootNote);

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
        enum class Stage { off, held, released };

        Stage stage = Stage::off;
        int note = 0;
        juce::uint32 order = 0;       // higher for voices that started later
        float gain = 0.0f;
        double position = 0.0;        // in the sample, or in cycles of the synth
        double increment = 0.0;       // for each output sample, without the pitch wheel
        double bend = 0.0;            // in semitones, moving towards the target
        double targetBend = 0.0;
        double heldFor = 0.0;         // in seconds
        double releaseLevel = 1.0;    // falls to 0 once released
        float level = 0.0f;           // of the envelope when the note was released
    };

    void handleMidi (const juce::MidiMessage&);
    void startNote (int note, float velocity);
    void releaseNotes (int note);     // all of them for -1
    void render (juce::AudioBuffer<float>&, int start, int numSamples);
    void renderVoice (Voice&, juce::AudioBuffer<float>&, int start, int numSamples) const;
    float getEnvelope (const Voice&) const;
    Voice* getNewestVoice();

    std::array<Voice, 16> voices;
    juce::uint32 numStarted = 0;
    double wheelSemitones = 0.0;
    bool hasWheelMoved = false;       // and the newest voice does not know yet

    // The sound and the sample are set before playback starts, and never change after that.
    Sound sound = Sound::bass;
    bool usesSample = false;
    juce::AudioBuffer<float> sample;
    double sampleFileRate = 44100.0;
    int sampleRootNote = 60;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BassPlugin)
};
