#include "TestHelpers.h"
#include "BeatExporter.h"
#include "PatternPlayback.h"
#include "PianoPlugin.h"

#include <complex>

class ExportTests  : public juce::UnitTest
{
public:
    ExportTests()  : juce::UnitTest ("Export", "AIDrivenDAW") {}

    // Created here rather than with the test object, which exists before JUCE is initialised.
    void initialise() override    { host = std::make_unique<TestHelpers::TestEngine>(); }
    void shutdown() override      { host.reset(); }

    void runTest() override
    {
        const TestHelpers::TemporaryFolder temp;
        const auto master = temp.folder.getChildFile ("beat.wav");

        // At 125 BPM a step is 0.12 s, so the pattern is 1.92 s: 92160 samples at 48 kHz.
        BeatProject project;
        project.tempoBpm = 125.0;
        project.patterns[0].drums.setStep (0, 0, { true, 127, 0 });
        project.patterns[0].drums.setStep (0, 4, { true, 64, 10 });     // 10 ticks are 5 ms
        project.patterns[0].drums.setStep (1, 15, { true, 127, 0 });
        project.channels[0].sample = TestHelpers::writeSample (temp.folder.getChildFile ("kick.wav"), 0.5f, 0.01);
        project.channels[1].sample = TestHelpers::writeSample (temp.folder.getChildFile ("snare.wav"), 0.25f, 0.5);

        const float masterGain = juce::Decibels::decibelsToGain (static_cast<float> (project.masterVolumeDb));

        beginTest ("The file is 24-bit stereo with every hit in place");
        {
            const auto outcome = run (project, master, options (2, 48000.0, false, false));
            expect (outcome.files == juce::Array<juce::File> { master });
            expect (outcome.clipped.isEmpty());

            const auto audio = read (master);
            expectEquals (audio.bitsPerSample, 24);
            expectEquals (audio.numChannels, 2);
            expectEquals (audio.sampleRate, 48000.0);
            expectEquals (static_cast<int> (audio.left.size()), 2 * 92160);

            const auto hits = TestHelpers::findHits (audio.left);
            const std::vector<int> expected { 0, 23280, 86400, 92160 + 23280, 92160 + 86400 };   // the kick at 92160 is under the snare's tail
            expectEquals (static_cast<int> (hits.size()), static_cast<int> (expected.size()));

            for (size_t i = 0; i < juce::jmin (hits.size(), expected.size()); ++i)
                expectWithinAbsoluteError (hits[i], expected[i], 1);

            expectWithinAbsoluteError (audio.left[240], 0.5f * masterGain, 0.001f);
            expectWithinAbsoluteError (audio.left[23280 + 240], 0.5f * masterGain * 64.0f / 127.0f, 0.001f);
            expectWithinAbsoluteError (audio.left[92160 + 240], 0.75f * masterGain, 0.001f);
        }

        beginTest ("Ringing out adds the tail of the last hit");
        {
            run (project, master, options (1, 48000.0, true, false));
            expectEquals (static_cast<int> (read (master).left.size()), 86400 + 24000);
        }

        beginTest ("Other sample rates keep the timing");
        {
            for (const double rate : { 44100.0, 96000.0 })
            {
                run (project, master, options (1, rate, false, false));
                const auto audio = read (master);
                expectEquals (audio.sampleRate, rate);
                expectWithinAbsoluteError (static_cast<int> (audio.left.size()), juce::roundToInt (1.92 * rate), 1);

                const auto hits = TestHelpers::findHits (audio.left);
                expect (hits.size() >= 3);

                if (hits.size() >= 3)
                    expectWithinAbsoluteError (hits[1] / rate, 0.485, 0.0001);
            }
        }

        beginTest ("Stems line up with the master and add up to it");
        {
            auto mixed = project;
            mixed.channels[0].pan = -0.5;
            mixed.channels[1].volumeDb = -6.0;

            const auto outcome = run (mixed, master, options (1, 48000.0, true, true));
            expectEquals (outcome.files.size(), 3);
            expect (outcome.files.getLast().getFileName() == "beat - Snare.wav");

            const auto whole = read (master);
            const auto kick = read (temp.folder.getChildFile ("beat - Kick.wav"));
            const auto snare = read (temp.folder.getChildFile ("beat - Snare.wav"));
            expect (kick.left.size() == whole.left.size() && snare.left.size() == whole.left.size());

            float largestError = 0.0f;

            for (size_t i = 0; i < juce::jmin (whole.left.size(), kick.left.size(), snare.left.size()); ++i)
                largestError = juce::jmax (largestError, std::abs (whole.left[i] - kick.left[i] - snare.left[i]));

            expectLessThan (largestError, 0.00001f);
            expectGreaterThan (kick.left[240], kick.right[240]);
        }

        beginTest ("Mute and solo are respected");
        {
            auto muted = project;
            muted.channels[1].muted = true;
            expectEquals (run (muted, master, options (1, 48000.0, false, true)).files.size(), 2);
            expectEquals (static_cast<int> (TestHelpers::findHits (read (master).left).size()), 2);

            auto soloed = project;
            soloed.channels[1].soloed = true;
            run (soloed, master, options (1, 48000.0, false, false));
            expectEquals (static_cast<int> (TestHelpers::findHits (read (master).left).size()), 1);
        }

        beginTest ("The master volume is applied");
        {
            auto quiet = project;
            quiet.masterVolumeDb = -20.0;
            run (quiet, master, options (1, 48000.0, false, false));
            expectWithinAbsoluteError (read (master).left[240], 0.05f, 0.001f);
        }

        beginTest ("Clipping is reported");
        {
            auto loud = project;
            loud.channels[0].sample = TestHelpers::writeSample (temp.folder.getChildFile ("loud.wav"), 0.99f, 0.01);
            loud.channels[0].volumeDb = 6.0;
            expect (run (loud, master, options (1, 48000.0, false, false)).clipped.contains (master));
        }

        beginTest ("Melody notes play in time, in tune and for their length");
        {
            // At 125 BPM a tick is 24 samples. The loop is two bars, and the drums repeat under it.
            auto song = project;
            song.channels[1].sample = juce::File();
            song.patterns[0].melody.bars = 2;
            song.patterns[0].melody.notes = { { 960, 960, PatternPlayback::sampleRootNote, 100 },
                                  { 4800, 480, PatternPlayback::sampleRootNote + 12, 100 },
                                  { 7560, 480, PatternPlayback::sampleRootNote, 100 },     // cut at the end of the loop
                                  { 9000, 480, PatternPlayback::sampleRootNote, 100 } };   // beyond it

            const auto stem = temp.folder.getChildFile ("beat - 808 Bass.wav");

            for (const bool useSample : { true, false })
            {
                song.channels[BeatProject::melodyChannel].sample
                    = useSample ? TestHelpers::writeSample (temp.folder.getChildFile ("808.wav"), 0.5f, 3.0, 48000.0, 65.406) : juce::File();

                expectEquals (run (song, master, options (2, 48000.0, false, true)).files.size(), 3);
                const auto bass = read (stem).left;
                expectEquals (static_cast<int> (bass.size()), 4 * 92160);

                // Sound starts within 1 ms, and stops within 60 ms of the note's end.
                for (const int loop : { 0, 2 * 92160 })
                {
                    for (const auto& [start, end] : { std::pair (23040, 46080), std::pair (115200, 126720), std::pair (181440, 184320) })
                    {
                        expectLessThan (peak (bass, loop + start - 1000, loop + start - 1), 0.001f);
                        expectGreaterThan (peak (bass, loop + start, loop + start + (useSample ? 48 : 480)), 0.02f);
                        expectGreaterThan (peak (bass, loop + end - 1000, loop + end), 0.05f);

                        if (end < 184320)
                            expectLessThan (peak (bass, loop + end + 2880, loop + end + 4000), 0.02f);
                    }
                }

                expectWithinAbsoluteError (measureFrequency (bass, 25000, 45000), 65.4, 1.5);
                expectWithinAbsoluteError (measureFrequency (bass, 116000, 126000), 130.8, 3.0);

                const auto kick = TestHelpers::findHits (read (temp.folder.getChildFile ("beat - Kick.wav")).left);
                expectEquals (static_cast<int> (kick.size()), 8);
            }
        }

        beginTest ("Notes glide to their new pitch, and the next note starts at its own");
        {
            // At 125 BPM a tick is 24 samples.
            auto song = project;
            song.patterns[0].melody.notes = { { 0, 1920, 36, 100 }, { 1920, 960, 36, 100 }, { 2880, 960, 36, 100 } };
            song.patterns[0].melody.notes[0].setGlide (12);
            song.patterns[0].melody.notes[2].setGlide (-5);

            for (const bool useSample : { true, false })
            {
                song.channels[BeatProject::melodyChannel].sample
                    = useSample ? TestHelpers::writeSample (temp.folder.getChildFile ("808.wav"), 0.5f, 6.0, 44100.0, 65.406) : juce::File();

                run (song, master, options (2, 48000.0, false, true));
                const auto bass = read (temp.folder.getChildFile ("beat - 808 Bass.wav")).left;

                for (const int loop : { 0, 92160 })
                {
                    expectWithinAbsoluteError (measureFrequency (bass, loop + 1000, loop + 23000), 65.4, 1.0);
                    expectWithinAbsoluteError (measureFrequency (bass, loop + 30000, loop + 46000), 130.8, 1.0);
                    expectWithinAbsoluteError (measureFrequency (bass, loop + 49000, loop + 69000), 65.4, 1.0);
                    expectWithinAbsoluteError (measureFrequency (bass, loop + 71600, loop + 80500), 65.4, 1.5);
                    expectWithinAbsoluteError (measureFrequency (bass, loop + 87000, loop + 92160), 49.0, 1.5);
                }

                // No clicks: between samples, a sine of this level never changes faster than this.
                float largestStep = 0.0f;

                for (size_t i = 1000; i < 46000; ++i)
                    largestStep = juce::jmax (largestStep, std::abs (bass[i] - bass[i - 1]));

                expectLessThan (largestStep, 1.1f * peak (bass, 1000, 46000) * static_cast<float> (juce::MathConstants<double>::twoPi * 130.8 / 48000.0));
            }
        }

        beginTest ("A held note keeps its pitch when another one starts");
        {
            auto song = project;
            song.channels[BeatProject::melodyChannel].sample = juce::File();
            song.patterns[0].melody.notes = { { 0, 3840, 36, 100 }, { 1920, 960, 48, 1 } };
            song.patterns[0].melody.notes[0].glideSemitones = 7;

            run (song, master, options (1, 48000.0, false, true));
            const auto bass = read (temp.folder.getChildFile ("beat - 808 Bass.wav")).left;
            expectWithinAbsoluteError (measureFrequency (bass, 1000, 46000), 98.0, 1.0);
            expectWithinAbsoluteError (measureFrequency (bass, 73000, 91000), 98.0, 1.0);
        }

        beginTest ("The grand piano plays in time and in tune, on its own channel");
        {
            // A chord and single notes, on recorded keys and between them. At 125 BPM a tick is 24 samples.
            BeatProject song;
            song.tempoBpm = 125.0;
            song.patterns[0].piano = { { 960, 960, 48, 100 }, { 960, 960, 55, 100 }, { 960, 960, 64, 100 } };
            run (song, master, options (1, 48000.0, false, true));
            const auto stem = temp.folder.getChildFile ("beat - Piano.wav");
            const auto chord = read (stem).left;
            expectEquals (static_cast<int> (chord.size()), 92160);
            expect (BeatExporter::getStemFiles (song, master, options (1, 48000.0, false, true)) == juce::Array<juce::File> { stem });
            expectLessThan (peak (chord, 0, 23039), 0.0001f);
            expectGreaterThan (peak (chord, 23040, 23040 + 480), 0.02f);       // within 10 ms
            expectGreaterThan (peak (chord, 40000, 46080), 0.02f);
            expectLessThan (peak (chord, 46080 + 36000, 92160), 0.0001f);      // silent 0.75 s after the end

            for (const int note : { 48, 55, 64 })
                expectWithinAbsoluteError (measureCents (chord, 26000, 46000, note), 0.0, 12.0);

            for (const int note : { 33, 59, 60, 61, 62, 84 })
            {
                song.patterns[0].piano = { { 0, 3840, note, 80 } };
                run (song, master, options (1, 48000.0, false, true));
                expectWithinAbsoluteError (measureCents (read (stem).left, 4000, 52000, note), 0.0, 12.0);
            }

            // The tail of the last note is not cut.
            song.patterns[0].piano = { { 2880, 960, 60, 100 } };
            run (song, master, options (1, 48000.0, true, true));
            const auto tail = read (stem).left;
            expectEquals (static_cast<int> (tail.size()), 92160 + 36000);
            expectLessThan (std::abs (tail.back()), 0.0001f);
        }

        beginTest ("The piano gets louder with every step of velocity, also from one recording to the next");
        {
            BeatProject song;
            song.tempoBpm = 125.0;
            const std::vector<int> velocities { 1, 20, 40, 50, 51, 60, 76, 77, 92, 104, 105, 127 };

            for (const int note : { 36, 60, 67, 79 })
            {
                double last = -200.0;

                for (const int velocity : velocities)
                {
                    song.patterns[0].piano = { { 0, 960, note, velocity } };
                    run (song, master, options (1, 48000.0, false, false));
                    const auto audio = read (master);
                    double energy = 0.0;

                    for (size_t i = 0; i < 24000; ++i)
                        energy += static_cast<double> (audio.left[i] * audio.left[i] + audio.right[i] * audio.right[i]);

                    const double level = 10.0 * std::log10 (energy / 48000.0);
                    expectGreaterThan (level, last - 1.5);    // two recordings are never exactly alike
                    last = level;
                }

                expectWithinAbsoluteError (last, -20.0, 8.0);
            }
        }

        beginTest ("The piano channel plays a sample instead, if it has one");
        {
            BeatProject song;
            song.tempoBpm = 125.0;
            song.channels[BeatProject::pianoChannel].sample = TestHelpers::writeSample (temp.folder.getChildFile ("keys.wav"), 0.5f, 3.0, 48000.0, 261.63);
            song.patterns[0].piano = { { 0, 3840, PatternPlayback::pianoSampleRootNote + 12, 100 } };
            run (song, master, options (1, 48000.0, false, false));
            expectWithinAbsoluteError (measureFrequency (read (master).left, 1000, 60000), 523.3, 2.0);
        }

        beginTest ("The melody plays its own notes beside the bass, on its own stem");
        {
            auto song = project;
            song.channels[BeatProject::melodyChannel].sample = juce::File();
            song.patterns[0].melody.notes = { { 0, 3840, 36, 100 } };
            song.patterns[0].lead = { { 960, 960, 60, 100 }, { 2880, 480, 67, 100 } };

            for (const bool useSample : { true, false })
            {
                // Recorded at C5, where it has to come out unchanged.
                song.channels[BeatProject::leadChannel].sample
                    = useSample ? TestHelpers::writeSample (temp.folder.getChildFile ("bell.wav"), 0.5f, 3.0, 48000.0, 261.63) : juce::File();

                run (song, master, options (1, 48000.0, false, true));
                const auto melody = read (temp.folder.getChildFile ("beat - Melody.wav")).left;
                expectLessThan (peak (melody, 0, 23039), 0.001f);
                expectGreaterThan (peak (melody, 23040, 23520), 0.02f);
                expectLessThan (peak (melody, 58000, 69000), 0.001f);

                // Late in the note, when the bell has lost its overtones.
                expectWithinAbsoluteError (measureFrequency (melody, 38000, 46000), 261.6, 3.0);

                const auto bass = read (temp.folder.getChildFile ("beat - 808 Bass.wav")).left;
                expectWithinAbsoluteError (measureFrequency (bass, 1000, 91000), 65.4, 1.0);
            }
        }

        beginTest ("A song plays its patterns where the playlist has them");
        {
            auto song = project;
            song.patterns.push_back ({ "Pattern 2", {}, {} });
            song.patterns[1].drums.setStep (0, 8, { true, 127, 0 });
            song.playlist = { { 1, 3, 0 }, { 0, 0, 2 }, { 1, 1, 2 } };    // bar 2 is empty and bar 3 has both

            auto choice = options (4, 48000.0, false, true);
            choice.wholeSong = true;
            expectEquals (run (song, master, choice).files.size(), 3);

            const auto kick = TestHelpers::findHits (read (temp.folder.getChildFile ("beat - Kick.wav")).left);
            expectEquals (static_cast<int> (read (master).left.size()), 3 * 92160);
            const std::vector<int> expected { 46080, 184320, 184320 + 23280, 184320 + 46080 };
            expectEquals (static_cast<int> (kick.size()), static_cast<int> (expected.size()));

            for (size_t i = 0; i < juce::jmin (kick.size(), expected.size()); ++i)
                expectWithinAbsoluteError (kick[i], expected[i], 1);

            song.playlist.clear();
            BeatExporter exporter (host->engine);
            expect (exporter.start (song, master, choice, [] (const auto&) {}).failed());
        }

        beginTest ("Failures leave an existing file alone");
        {
            const auto before = read (master).left;
            BeatExporter exporter (host->engine);
            const auto start = [&] (const BeatProject& p) { return exporter.start (p, master, {}, [] (const auto&) {}); };

            expect (start (BeatProject()).failed());

            auto missing = project;
            missing.channels[0].sample = temp.folder.getChildFile ("missing.wav");
            expect (start (missing).failed());

            expect (exporter.start (project, master, options (32, 96000.0, true, true), [this] (const auto&) { expect (false, "Cancelled exports do not finish"); }).wasOk());
            expect (exporter.isRunning());
            expect (start (project).failed());
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
            exporter.cancel();
            expect (! exporter.isRunning());
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);

            expect (read (master).left == before);
            expectEquals (temp.folder.findChildFiles (juce::File::findFiles, false, "*temp*").size(), 0);
        }
    }

private:
    static ExportOptions options (int repeats, double sampleRate, bool letTailsRingOut, bool includeStems)
    {
        return { false, 0, repeats, sampleRate, letTailsRingOut, includeStems };
    }

    struct Audio
    {
        double sampleRate = 0.0;
        int bitsPerSample = 0, numChannels = 0;
        std::vector<float> left, right;
    };

    static Audio read (const juce::File& file)
    {
        const std::unique_ptr<juce::AudioFormatReader> reader (
            juce::WavAudioFormat().createReaderFor (file.createInputStream().release(), true));

        if (reader == nullptr)
            return {};

        juce::AudioBuffer<float> buffer (2, static_cast<int> (reader->lengthInSamples));
        reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);

        const auto channel = [&buffer] (int index)
        {
            return std::vector<float> (buffer.getReadPointer (index), buffer.getReadPointer (index) + buffer.getNumSamples());
        };

        return { reader->sampleRate, static_cast<int> (reader->bitsPerSample), static_cast<int> (reader->numChannels),
                 channel (0), channel (1) };
    }

    static float peak (const std::vector<float>& audio, int start, int end)
    {
        float result = 0.0f;

        for (int i = juce::jmax (0, start); i < juce::jmin (end, static_cast<int> (audio.size())); ++i)
            result = juce::jmax (result, std::abs (audio[static_cast<size_t> (i)]));

        return result;
    }

    /** From the time between the first and last upward zero crossings. */
    static double measureFrequency (const std::vector<float>& audio, int start, int end)
    {
        int first = -1, last = -1, count = 0;

        for (int i = start + 1; i < juce::jmin (end, static_cast<int> (audio.size())); ++i)
        {
            if (audio[static_cast<size_t> (i - 1)] < 0.0f && audio[static_cast<size_t> (i)] >= 0.0f)
            {
                if (first < 0)
                    first = i;

                last = i;
                ++count;
            }
        }

        return count > 1 ? 48000.0 * (count - 1) / (last - first) : 0.0;
    }

    /** How far the strongest frequency near a note is from that note. */
    static double measureCents (const std::vector<float>& audio, int start, int end, int note)
    {
        double best = 0.0, strongest = 0.0;

        for (int cents = -80; cents <= 80; cents += 2)
        {
            const double step = juce::MathConstants<double>::twoPi * juce::MidiMessage::getMidiNoteInHertz (note) * std::exp2 (cents / 1200.0) / 48000.0;
            std::complex<double> sum;

            for (int i = start; i < juce::jmin (end, static_cast<int> (audio.size())); ++i)
            {
                const double window = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (i - start) / (end - start));
                sum += window * static_cast<double> (audio[static_cast<size_t> (i)]) * std::polar (1.0, step * i);
            }

            if (std::abs (sum) > strongest)
            {
                strongest = std::abs (sum);
                best = cents;
            }
        }

        return strongest > 0.0 ? best : 1000.0;
    }

    BeatExporter::Outcome run (const BeatProject& project, const juce::File& file, const ExportOptions& options)
    {
        BeatExporter exporter (host->engine);
        BeatExporter::Outcome outcome;
        bool isFinished = false;

        const auto started = exporter.start (project, file, options, [&] (const auto& o) { outcome = o; isFinished = true; });
        expect (started.wasOk(), started.getErrorMessage());

        for (int i = 0; i < 2000 && started.wasOk() && ! isFinished; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);

        expect (isFinished, "The export did not finish");
        expect (outcome.result.wasOk(), outcome.result.getErrorMessage());
        return outcome;
    }

    std::unique_ptr<TestHelpers::TestEngine> host;
};

static ExportTests exportTests;
