#include "BeatExporter.h"
#include "PatternPlayback.h"

namespace te = tracktion;

namespace
{
    constexpr int bitDepth = 24;

    bool isAudible (const BeatProject& project, int lane)
    {
        const auto& channel = project.channels[static_cast<size_t> (lane)];

        if (channel.muted || channel.sample == juce::File())
            return false;

        if (! channel.soloed)
            for (const auto& other : project.channels)
                if (other.soloed)
                    return false;

        for (const auto& step : project.pattern.getLane (lane).steps)
            if (step.enabled)
                return true;

        return false;
    }

    juce::File getStemFile (const BeatProject& project, int lane, const juce::File& master)
    {
        return master.getSiblingFile (master.getFileNameWithoutExtension() + " - "
                                        + project.pattern.getLane (lane).name + ".wav");
    }

    bool reachesFullScale (te::Engine& engine, const juce::File& file)
    {
        const std::unique_ptr<juce::AudioFormatReader> reader (
            engine.getAudioFileFormatManager().getWavFormat()->createReaderFor (file.createInputStream().release(), true));

        if (reader == nullptr)
            return false;

        std::vector<juce::Range<float>> levels (reader->numChannels);
        reader->readMaxLevels (0, reader->lengthInSamples, levels.data(), static_cast<int> (levels.size()));

        // The largest positive 24-bit value is slightly below 1.
        for (const auto& level : levels)
            if (level.getEnd() >= 0.9999998f || level.getStart() <= -0.9999998f)
                return true;

        return false;
    }
}

BeatExporter::BeatExporter (te::Engine& e)  : engine (e) {}

BeatExporter::~BeatExporter()
{
    cancel();
}

juce::Array<juce::File> BeatExporter::getStemFiles (const BeatProject& project, const juce::File& masterFile)
{
    juce::Array<juce::File> files;

    for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
        if (isAudible (project, lane))
            files.add (getStemFile (project, lane, masterFile));

    return files;
}

juce::Result BeatExporter::start (const BeatProject& project, const juce::File& masterFile,
                                  const ExportOptions& options, std::function<void (const Outcome&)> onFinished)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (isRunning())
        return juce::Result::fail ("An export is already running.");

    if (getStemFiles (project, masterFile).isEmpty())
        return juce::Result::fail ("There is nothing to hear. Turn on some steps in a channel with a sample.");

    edit = te::Edit::createSingleTrackEdit (engine, te::Edit::forRendering);

    if (edit == nullptr)
        return juce::Result::fail ("Tracktion Engine could not create an Edit.");

    edit->tempoSequence.getTempo (0)->setBpm (project.tempoBpm);

    PatternPlayback playback (*edit);

    for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
    {
        const auto& channel = project.channels[static_cast<size_t> (lane)];

        // The other channels stay empty, which takes care of mute and solo.
        if (! isAudible (project, lane))
            continue;

        playback.restoreSample (lane, channel.sample);
        playback.setLaneVolumeDb (lane, static_cast<float> (channel.volumeDb));
        playback.setLanePan (lane, static_cast<float> (channel.pan));
    }

    if (const auto update = playback.update (project.pattern); update.isError)
        return juce::Result::fail (update.message);

    // Repeat the pattern as clips, so that tails carry over from one bar to the next.
    const auto patternLength = edit->getTransport().getLoopRange().getLength();
    length = patternLength * static_cast<double> (options.repeats);
    const auto tracks = te::getAudioTracks (*edit);

    for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
    {
        const auto clips = tracks[lane]->getClips();   // a copy, as insertion changes the list

        for (auto* clip : clips)
        {
            auto* source = dynamic_cast<te::WaveAudioClip*> (clip);

            if (source == nullptr)
                continue;

            source->setResamplingQuality (te::ResamplingQuality::sincBest);
            const auto time = source->getPosition().time;

            for (int repeat = 1; repeat < options.repeats; ++repeat)
            {
                const auto copy = tracks[lane]->insertWaveClip (source->getName(), source->getOriginalFile(),
                                                                { time + patternLength * static_cast<double> (repeat), {} }, false);

                if (copy == nullptr)
                    return juce::Result::fail ("Tracktion Engine could not create a clip.");

                copy->setUsesProxy (false);
                copy->setGainDB (source->getGainDB());
                copy->setResamplingQuality (te::ResamplingQuality::sincBest);
            }

            // The same end for every file, so that stems line up with the master.
            if (options.letTailsRingOut)
                length = juce::jmax (length, te::toDuration (time.getEnd()) + patternLength * static_cast<double> (options.repeats - 1));
        }
    }

    sampleRate = options.sampleRate;
    callback = std::move (onFinished);
    outcome = {};
    currentJob = 0;
    jobs.push_back ({ masterFile, {} });

    if (options.includeStems)
        for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
            if (isAudible (project, lane))
                jobs.push_back ({ getStemFile (project, lane, masterFile), te::toBitSet ({ tracks[lane] }) });

    startNextJob();
    return juce::Result::ok();
}

void BeatExporter::startNextJob()
{
    const auto& job = jobs[currentJob];
    temporaryFile = std::make_unique<juce::TemporaryFile> (job.destination);
    renderError.clear();

    te::Renderer::Parameters parameters (*edit);
    parameters.destFile = temporaryFile->getFile();
    parameters.audioFormat = engine.getAudioFileFormatManager().getWavFormat();
    parameters.bitDepth = bitDepth;
    parameters.sampleRateForAudio = sampleRate;
    parameters.time = { {}, length };
    parameters.tracksToDo = job.tracks;
    parameters.canRenderInMono = false;
    parameters.useMasterPlugins = true;    // the master volume, which playback applies too

    render = te::EditRenderer::render (parameters, [this] (const auto& result)
    {
        if (! result)
            renderError = juce::String (result.error());

        triggerAsyncUpdate();
    });
}

void BeatExporter::handleAsyncUpdate()
{
    render.reset();   // waits for the render thread, which has nothing left to do

    if (renderError.isNotEmpty())
        return finish (juce::Result::fail (renderError));

    const auto destination = jobs[currentJob].destination;
    const bool isClipped = reachesFullScale (engine, temporaryFile->getFile());

    if (! temporaryFile->overwriteTargetFileWithTemporary())
        return finish (juce::Result::fail ("Could not write " + destination.getFileName() + "."));

    outcome.files.add (destination);

    if (isClipped)
        outcome.clipped.add (destination);

    if (++currentJob < jobs.size())
        startNextJob();
    else
        finish (juce::Result::ok());
}

void BeatExporter::finish (const juce::Result& result)
{
    outcome.result = result;
    const auto finished = std::exchange (outcome, {});
    const auto onFinished = std::exchange (callback, nullptr);
    cancel();   // clears the job

    if (onFinished != nullptr)
        onFinished (finished);
}

void BeatExporter::cancel()
{
    JUCE_ASSERT_MESSAGE_THREAD

    render.reset();   // stops the render and waits for its thread
    cancelPendingUpdate();
    temporaryFile.reset();
    jobs.clear();
    edit.reset();
    callback = nullptr;
}

float BeatExporter::getProgress() const
{
    if (jobs.empty() || render == nullptr)
        return 0.0f;

    return (static_cast<float> (currentJob) + render->getProgress()) / static_cast<float> (jobs.size());
}
