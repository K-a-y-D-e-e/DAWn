#include "TestHelpers.h"
#include "CoProducerClient.h"

/** Uses the real co-producer. Run it by name, from inside the folder of the installed app. */
class InstalledAppTests  : public juce::UnitTest
{
public:
    InstalledAppTests()  : juce::UnitTest ("Installed app", "AIDrivenDAW installed") {}

    void runTest() override
    {
        const auto folder = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
        CoProducerClient client;

        beginTest ("The app has its own co-producer");
        {
            const auto command = CoProducerClient::getDefaultLaunchCommand();
            expect (command.size() == 2 && juce::File (command[0]).isAChildOf (folder), command.joinIntoString (" "));
        }

        beginTest ("The co-producer starts and writes a beat");
        {
            juce::Result result = juce::Result::fail ("No answer");
            GeneratedBeat beat;
            client.requestBeat ("dark trap, 142 BPM, F# minor", "model", [&] (const juce::Result& r, const GeneratedBeat& b) { result = r; beat = b; });
            waitFor (client);
            expect (result.wasOk(), result.getErrorMessage());
            expect (beat.hasModelDrums && beat.key == "F# minor" && ! beat.patterns.empty());
            expectEquals (beat.tempoBpm, 142.0);
        }

        beginTest ("The co-producer analyzes a track");
        {
            const TestHelpers::TemporaryFolder temporary;
            const auto file = temporary.folder.getChildFile (juce::String::fromUTF8 ("caf\xc3\xa9 beat.wav"));
            writeClicks (file, 120.0);

            juce::Result result = juce::Result::fail ("No answer");
            ReferenceAnalysis analysis;
            client.requestAnalysis (file, [&] (const juce::Result& r, const ReferenceAnalysis& a) { result = r; analysis = a; });
            waitFor (client);
            expect (result.wasOk(), result.getErrorMessage());
            expectWithinAbsoluteError (analysis.tempoBpm, 120.0, 1.0);
        }
    }

private:
    static void waitFor (const CoProducerClient& client)
    {
        while (client.isBusy())    // the client has its own time limits
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    }

    /** Sixteen seconds of a low note on every beat. */
    static void writeClicks (const juce::File& file, double tempoBpm)
    {
        constexpr double sampleRate = 44100.0;
        juce::AudioBuffer<float> audio (1, static_cast<int> (16.0 * sampleRate));

        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const double secondsSinceBeat = std::fmod (i / sampleRate, 60.0 / tempoBpm);
            audio.setSample (0, i, static_cast<float> (0.8 * std::exp (-20.0 * secondsSinceBeat)
                                                        * std::sin (juce::MathConstants<double>::twoPi * 110.0 * secondsSinceBeat)));
        }

        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        const auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                                                .withSampleRate (sampleRate)
                                                                                .withNumChannels (1)
                                                                                .withBitsPerSample (24));
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }
};

static InstalledAppTests installedAppTests;
