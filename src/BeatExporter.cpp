#include "BeatExporter.h"
#include "PatternPlayback.h"

namespace te = tracktion;

namespace
{
    constexpr int bitDepth = 24;

    Sequence getSequence (const BeatProject& project, const ExportOptions& options)
    {
        return options.wholeSong ? Sequence::fromSong (project)
                                 : Sequence::fromPattern (project.patterns[static_cast<size_t> (options.patternIndex)], options.repeats);
    }

    /** Whether a channel plays anything, taking mute and solo into account. */
    bool isAudible (const BeatProject& project, const Sequence& sequence, int index)
    {
        const auto& channel = project.channels[static_cast<size_t> (index)];

        if (channel.muted || (channel.sample == juce::File() && ! BeatProject::playsNotes (index)))
            return false;

        if (! channel.soloed)
            for (const auto& other : project.channels)
                if (other.soloed)
                    return false;

        return BeatProject::playsNotes (index) ? ! sequence.getNotes (index).empty()
                                               : ! sequence.hits[static_cast<size_t> (index)].empty();
    }

    juce::File getStemFile (int channel, const juce::File& master)
    {
        return master.getSiblingFile (master.getFileNameWithoutExtension() + " - "
                                        + BeatProject::getChannelName (channel) + ".wav");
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

juce::Array<juce::File> BeatExporter::getStemFiles (const BeatProject& project, const juce::File& masterFile,
                                                   const ExportOptions& options)
{
    const auto sequence = getSequence (project, options);
    juce::Array<juce::File> files;

    for (int index = 0; index < BeatProject::numChannels; ++index)
        if (isAudible (project, sequence, index))
            files.add (getStemFile (index, masterFile));

    return files;
}

juce::Result BeatExporter::start (const BeatProject& project, const juce::File& masterFile,
                                  const ExportOptions& options, std::function<void (const Outcome&)> onFinished)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (isRunning())
        return juce::Result::fail ("An export is already running.");

    auto sequence = getSequence (project, options);

    if (getStemFiles (project, masterFile, options).isEmpty())
        return juce::Result::fail (options.wholeSong && project.playlist.empty() ? "The playlist is empty. Place some patterns in it first."
                                       : "There is nothing to hear. Turn on some steps in a channel with a sample, or draw some notes.");

    // Whatever goes wrong below, nothing is left behind.
    juce::ErasedScopeGuard cleanUp { [this] { cancel(); } };

    edit = te::Edit::createSingleTrackEdit (engine, te::Edit::forRendering);

    if (edit == nullptr)
        return juce::Result::fail ("Tracktion Engine could not create an Edit.");

    edit->tempoSequence.getTempo (0)->setBpm (project.tempoBpm);

    playback = std::make_unique<PatternPlayback> (*edit);
    playback->setMasterVolumeDb (static_cast<float> (project.masterVolumeDb));
    std::array<bool, BeatProject::numChannels> audible {};
    auto heard = project;    // without the plugins of silent channels

    for (int index = 0; index < BeatProject::numChannels; ++index)
        audible[static_cast<size_t> (index)] = isAudible (project, sequence, index);

    for (int index = 0; index < BeatProject::numChannels; ++index)
    {
        const auto& channel = project.channels[static_cast<size_t> (index)];

        // Muted channels, and those silenced by a solo, are left out.
        if (! audible[static_cast<size_t> (index)])
        {
            if (BeatProject::playsNotes (index))
                sequence.getNotes (index).clear();
            else
                sequence.hits[static_cast<size_t> (index)].clear();

            heard.channels[static_cast<size_t> (index)].effects.clear();
            heard.channels[static_cast<size_t> (index)].instrument.reset();
            continue;
        }

        playback->restoreSample (index, channel.sample);
        playback->setVolumeDb (index, static_cast<float> (channel.volumeDb));
        playback->setPan (index, static_cast<float> (channel.pan));
    }

    // Bypassed effects do nothing, so it does not matter if one is missing.
    std::erase_if (heard.masterEffects, [] (const auto& effect) { return effect.bypassed; });

    for (auto& channel : heard.channels)
        std::erase_if (channel.effects, [] (const auto& effect) { return effect.bypassed; });

    plugins = std::make_unique<PluginRack> (*edit, *playback);

    if (const auto missing = plugins->restore (heard); ! missing.isEmpty())
        return juce::Result::fail ("Cannot load " + missing.joinIntoString (", ") + ". Scan for plugins, or remove it from the mixer.");

    // After the plugins, because an instrument plays instead of the sample.
    if (const auto update = playback->update (sequence); update.isError)
        return juce::Result::fail (update.message);

    length = edit->getTransport().getLoopRange().getLength();
    const auto tracks = te::getAudioTracks (*edit);
    const auto end = length;

    for (int index = 0; index < tracks.size(); ++index)
    {
        for (auto* clip : tracks[index]->getClips())
        {
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip))
                wave->setResamplingQuality (te::ResamplingQuality::sincBest);

            // The same end for every file, so that stems line up with the master. A MIDI
            // clip gets time for its last note to fade after it is released.
            if (options.letTailsRingOut)
                length = juce::jmax (length, clip->isMidi() ? end + te::TimeDuration::fromSeconds (playback->getReleaseSeconds (index))
                                                            : te::toDuration (clip->getPosition().getEnd()));
        }
    }

    if (options.letTailsRingOut)
        length = length + te::TimeDuration::fromSeconds (plugins->getTailSeconds());

    sampleRate = options.sampleRate;
    callback = std::move (onFinished);
    outcome = {};
    currentJob = 0;
    jobs.push_back ({ masterFile, {} });

    if (options.includeStems)
        for (int index = 0; index < BeatProject::numChannels; ++index)
            if (audible[static_cast<size_t> (index)])
                jobs.push_back ({ getStemFile (index, masterFile), te::toBitSet ({ tracks[index] }) });

    cleanUp.release();
    startNextJob();
    return juce::Result::ok();
}

void BeatExporter::startNextJob()
{
    const auto& job = jobs[currentJob];
    temporaryFile = std::make_unique<juce::TemporaryFile> (job.destination);
    renderError.clear();
    plugins->setMasterEffectsActive (job.tracks.isZero());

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
    plugins.reset();
    playback.reset();
    edit.reset();
    callback = nullptr;
}

float BeatExporter::getProgress() const
{
    if (jobs.empty() || render == nullptr)
        return 0.0f;

    return (static_cast<float> (currentJob) + render->getProgress()) / static_cast<float> (jobs.size());
}
