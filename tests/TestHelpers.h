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
                                      .getNonexistentChildFile ("AIDrivenDAWTests", {}) };
    };

    /** Writes a mono WAV holding a constant level, whose start and gain are easy to find in a render. */
    inline juce::File writeSample (const juce::File& file, float level, double seconds, double sampleRate = 48000.0)
    {
        juce::AudioBuffer<float> audio (1, juce::roundToInt (seconds * sampleRate));

        for (int i = 0; i < audio.getNumSamples(); ++i)
            audio.setSample (0, i, level);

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
}
