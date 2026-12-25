#include <juce_audio_processors/juce_audio_processors.h>

/** The VST3 plugins used by the tests. The effect scales its input by a saved gain, half by
    default, and delays it by a latency that it reports. The synth plays a constant level.
*/
class TestPlugin  : public juce::AudioProcessor
{
public:
    static constexpr int latencySamples = 100;

    TestPlugin()
        : AudioProcessor (JucePlugin_IsSynth ? BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo())
                                             : BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo())
                                                                .withOutput ("Output", juce::AudioChannelSet::stereo()))
    {
        addParameter (gain = new juce::AudioParameterFloat ({ "gain", 1 }, "Gain", 0.0f, 1.0f, 0.5f));
    }

    const juce::String getName() const override                       { return JucePlugin_Name; }
    bool acceptsMidi() const override                                 { return JucePlugin_IsSynth; }
    bool producesMidi() const override                                { return false; }
    double getTailLengthSeconds() const override                      { return 0.0; }
    int getNumPrograms() override                                     { return 1; }
    int getCurrentProgram() override                                  { return 0; }
    void setCurrentProgram (int) override                             {}
    const juce::String getProgramName (int) override                  { return {}; }
    void changeProgramName (int, const juce::String&) override        {}
    bool hasEditor() const override                                   { return true; }
    juce::AudioProcessorEditor* createEditor() override               { return new juce::GenericAudioProcessorEditor (*this); }

    void prepareToPlay (double, int) override
    {
        if (! JucePlugin_IsSynth)
            setLatencySamples (latencySamples);

        for (auto& channel : delay)
            channel.fill (0.0f);

        position = 0;
        numKeysDown = 0;
    }

    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        if (JucePlugin_IsSynth)
        {
            int start = 0;

            for (const auto message : midi)
            {
                fill (audio, start, message.samplePosition);
                start = message.samplePosition;

                if (message.getMessage().isNoteOn())
                    ++numKeysDown;
                else if (message.getMessage().isNoteOff())
                    --numKeysDown;
            }

            fill (audio, start, audio.getNumSamples());
            return;
        }

        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            for (int channel = 0; channel < juce::jmin (2, audio.getNumChannels()); ++channel)
            {
                auto& stored = delay[static_cast<size_t> (channel)][static_cast<size_t> (position)];
                const float input = audio.getSample (channel, i);
                audio.setSample (channel, i, stored * *gain);
                stored = input;
            }

            position = (position + 1) % latencySamples;
        }
    }

    void getStateInformation (juce::MemoryBlock& data) override
    {
        juce::MemoryOutputStream (data, false).writeFloat (*gain);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (size == sizeof (float))
            *gain = juce::MemoryInputStream (data, static_cast<size_t> (size), false).readFloat();
    }

private:
    void fill (juce::AudioBuffer<float>& audio, int start, int end)
    {
        for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            juce::FloatVectorOperations::fill (audio.getWritePointer (channel, start), numKeysDown > 0 ? gain->get() : 0.0f, end - start);
    }

    juce::AudioParameterFloat* gain;
    std::array<std::array<float, latencySamples>, 2> delay {};
    int position = 0, numKeysDown = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TestPlugin)
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TestPlugin();
}
