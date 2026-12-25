#pragma once

#include <JuceHeader.h>

/** Files and engines for tests. Nothing here opens an audio device. */
namespace TestHelpers
{
    struct TemporaryFolder
    {
        TemporaryFolder()     { folder.createDirectory(); }
        ~TemporaryFolder()    { folder.deleteRecursively(); }

        const juce::File folder { juce::File::getSpecialLocation (juce::File::tempDirectory)
                                      .getChildFile ("AIDrivenDAWTests " + juce::Uuid().toString()) };    // several test runs may overlap
    };

    /** Writes a mono WAV. At 0 Hz it holds a constant level, whose start and gain are easy to find in a render. */
    inline juce::File writeSample (const juce::File& file, float level, double seconds,
                                   double sampleRate = 48000.0, double frequency = 0.0)
    {
        juce::AudioBuffer<float> audio (1, juce::roundToInt (seconds * sampleRate));

        for (int i = 0; i < audio.getNumSamples(); ++i)
            audio.setSample (0, i, level * static_cast<float> (std::cos (juce::MathConstants<double>::twoPi * frequency * i / sampleRate)));

        file.getParentDirectory().createDirectory();
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        const auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                                                .withSampleRate (sampleRate)
                                                                                .withNumChannels (1)
                                                                                .withBitsPerSample (24));
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        return file;
    }

    struct NoDeviceBehaviour  : public tracktion::EngineBehaviour
    {
        bool autoInitialiseDeviceManager() override    { return false; }
    };

    struct TestEngine
    {
        tracktion::Engine engine { "AIDrivenDAWTests", nullptr, std::make_unique<NoDeviceBehaviour>() };
        std::unique_ptr<tracktion::Edit> edit { tracktion::Edit::createSingleTrackEdit (engine) };
    };

    /** Plays an Edit through the engine's real playback graph, faster than real time. */
    class OfflineDevice
    {
    public:
        static constexpr double sampleRate = 48000.0;
        static constexpr int blockSize = 480;

        explicit OfflineDevice (tracktion::Engine& engine)
            : manager (engine.getDeviceManager()), device (manager.getHostedAudioDeviceInterface())
        {
            tracktion::HostedAudioDeviceInterface::Parameters parameters;
            parameters.sampleRate = sampleRate;
            parameters.blockSize = blockSize;
            parameters.inputChannels = 0;
            manager.setCpuLimitBeforeMuting (1000.0);
            device.initialise (parameters);
            device.prepareToPlay (sampleRate, blockSize);
            manager.dispatchPendingUpdates();
        }

        ~OfflineDevice()
        {
            manager.deviceManager.closeAudioDevice();
            manager.removeHostedAudioDeviceInterface();
        }

        /** Returns the left channel. The message loop runs between blocks, as it does in the app. */
        std::vector<float> play (double seconds)
        {
            std::vector<float> result;

            for (int block = juce::roundToInt (seconds * sampleRate / blockSize); --block >= 0;)
            {
                juce::AudioBuffer<float> audio (2, blockSize);
                juce::MidiBuffer midi;
                audio.clear();
                device.processBlock (audio, midi);
                result.insert (result.end(), audio.getReadPointer (0), audio.getReadPointer (0) + blockSize);
                juce::MessageManager::getInstance()->runDispatchLoopUntil (1);
            }

            return result;
        }

    private:
        tracktion::DeviceManager& manager;
        tracktion::HostedAudioDeviceInterface& device;
    };

    /** The indexes at which silence ends. */
    inline std::vector<int> findHits (const std::vector<float>& audio)
    {
        std::vector<int> hits;

        for (size_t i = 0; i < audio.size(); ++i)
            if (std::abs (audio[i]) > 0.01f && (i == 0 || std::abs (audio[i - 1]) <= 0.01f))
                hits.push_back (static_cast<int> (i));

        return hits;
    }
}
