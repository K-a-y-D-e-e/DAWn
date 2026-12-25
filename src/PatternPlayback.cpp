#include "PatternPlayback.h"

namespace te = tracktion;

namespace
{
    const juce::Identifier generatedClipProperty { "aiDawChannelRackClip" };

    /** The tick at which a step sounds, including swing and its micro offset.

        Swing is the position of each off-beat step within its pair of steps:
        50% is straight, 75% delays it by half a step.
    */
    int getStepTick (const DrumPattern& pattern, int lane, int step)
    {
        const int length = pattern.getStepLengthTicks();
        int tick = step * length + pattern.getStep (lane, step).microOffsetTicks;

        if (step % 2 != 0)
            tick += juce::roundToInt ((pattern.getSwingPercent() - 50.0) / 50.0 * length);

        // Nothing can start before the loop does.
        return juce::jmax (0, tick);
    }

    te::TimePosition tickToTime (te::Edit& edit, int tick)
    {
        const auto beats = static_cast<double> (tick) / PatternPlayback::ticksPerQuarterNote;
        return edit.tempoSequence.toTime (te::BeatPosition::fromBeats (beats));
    }
}

PatternPlayback::PatternPlayback (te::Edit& e)  : edit (e)
{
    // The tracks exist from the start so the mixer controls work before apply().
    edit.ensureNumberOfAudioTracks (DrumPattern::numLanes);

    for (auto* track : te::getAudioTracks (edit))
        if (track->getVolumePlugin() == nullptr)
            track->pluginList.addDefaultTrackPlugins (false);
}

te::AudioTrack* PatternPlayback::getTrack (int lane) const
{
    return te::getAudioTracks (edit)[lane];   // null if out of range
}

void PatternPlayback::setLaneVolumeDb (int lane, float decibels)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (auto* track = getTrack (lane))
        if (auto* volume = track->getVolumePlugin())
            volume->setVolumeDb (decibels);
}

void PatternPlayback::setLanePan (int lane, float pan)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (auto* track = getTrack (lane))
        if (auto* volume = track->getVolumePlugin())
            volume->setPan (pan);
}

void PatternPlayback::setLaneMuted (int lane, bool muted)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (auto* track = getTrack (lane))
        track->setMute (muted);
}

void PatternPlayback::setLaneSoloed (int lane, bool soloed)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (auto* track = getTrack (lane))
        track->setSolo (soloed);
}

int PatternPlayback::getPlayingStep (const DrumPattern& current, int lane) const
{
    const auto& pattern = applied ? *applied : current;
    const int patternTicks = DrumPattern::numSteps * pattern.getStepLengthTicks();

    const auto beats = edit.tempoSequence.toBeats (edit.getTransport().getPosition()).inBeats();
    // Wrapped, because the transport only loops once a pattern has been applied.
    const int tick = static_cast<int> (beats * ticksPerQuarterNote) % patternTicks;

    int playing = -1;

    for (int step = 0; step < DrumPattern::numSteps; ++step)
        if (getStepTick (pattern, lane, step) <= tick)
            playing = step;

    return playing;
}

juce::Result PatternPlayback::setSample (int lane, const juce::File& file)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (! file.hasFileExtension ("wav"))
        return juce::Result::fail ("Choose a .wav file.");

    if (! isReadable (file))
        return juce::Result::fail (file.getFileName() + " is not a readable audio file.");

    samples[static_cast<size_t> (lane)] = file;
    return juce::Result::ok();
}

bool PatternPlayback::restoreSample (int lane, const juce::File& file)
{
    JUCE_ASSERT_MESSAGE_THREAD

    samples[static_cast<size_t> (lane)] = file;
    return file == juce::File() || isReadable (file);
}

bool PatternPlayback::isReadable (const juce::File& file) const
{
    const te::AudioFile audio (edit.engine, file);
    return file.existsAsFile() && audio.isValid() && audio.getLength() > 0.0;
}

void PatternPlayback::removeGeneratedClips()
{
    for (auto* track : te::getAudioTracks (edit))
    {
        const auto clips = track->getClips();   // a copy, as removal changes the list

        for (auto* clip : clips)
            if (clip->state.hasProperty (generatedClipProperty))
                clip->removeFromParent();
    }
}

PatternPlayback::ApplyResult PatternPlayback::apply (const DrumPattern& pattern)
{
    JUCE_ASSERT_MESSAGE_THREAD

    edit.ensureNumberOfAudioTracks (DrumPattern::numLanes);
    const auto tracks = te::getAudioTracks (edit);

    if (tracks.size() < DrumPattern::numLanes)
        return { "Tracktion Engine could not create the drum tracks.", true };

    // Cleared first, so that disabled steps and emptied patterns stop sounding.
    removeGeneratedClips();
    applied = pattern;

    const auto loopEnd = tickToTime (edit, DrumPattern::numSteps * pattern.getStepLengthTicks());
    auto& transport = edit.getTransport();
    transport.setLoopRange ({ te::TimePosition(), loopEnd });
    transport.looping = true;

    int numClips = 0, numActive = 0, numFailed = 0;
    bool anySample = false;
    juce::StringArray lanesWithoutSample;

    for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
    {
        const auto& info = pattern.getLane (lane);
        const auto file = samples[static_cast<size_t> (lane)];
        const bool hasSample = file != juce::File();
        const auto sampleLength = hasSample ? te::AudioFile (edit.engine, file).getLength() : 0.0;

        anySample = anySample || hasSample;
        tracks[lane]->setName (info.name);

        for (int step = 0; step < DrumPattern::numSteps; ++step)
        {
            const auto& s = pattern.getStep (lane, step);

            if (! s.enabled)
                continue;

            ++numActive;

            if (! hasSample)
            {
                lanesWithoutSample.addIfNotAlreadyThere (info.name);
                continue;
            }

            if (sampleLength <= 0.0)   // moved or damaged since it was chosen
            {
                ++numFailed;
                continue;
            }

            const auto start = tickToTime (edit, getStepTick (pattern, lane, step));
            const auto clip = tracks[lane]->insertWaveClip (
                juce::String (info.name) + " " + juce::String (step + 1), file,
                { { start, te::TimeDuration::fromSeconds (sampleLength) }, {} }, false);

            if (clip == nullptr)
            {
                ++numFailed;
                continue;
            }

            clip->state.setProperty (generatedClipProperty, true, nullptr);
            clip->setUsesProxy (false);
            clip->setGainDB (juce::Decibels::gainToDecibels (static_cast<float> (s.velocity) / 127.0f));
            ++numClips;
        }
    }

    if (! anySample)
        return { "No sample loaded. Load a WAV file for at least one lane.", true };

    if (numActive == 0)
        return { "No active steps in the pattern.", true };

    if (numFailed > 0)
        return { "Could not create " + juce::String (numFailed) + " clip(s). Check the sample files.", true };

    if (numClips == 0)
        return { "No sample loaded for: " + lanesWithoutSample.joinIntoString (", "), true };

    auto message = "Applied " + juce::String (numClips) + " clip(s).";

    if (! lanesWithoutSample.isEmpty())
        message << " No sample for: " << lanesWithoutSample.joinIntoString (", ");

    return { message, false };
}
