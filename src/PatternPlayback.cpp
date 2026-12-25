#include "PatternPlayback.h"

namespace te = tracktion;

namespace
{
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
    // The tracks exist from the start so the mixer controls work before update().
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

int PatternPlayback::getPlayingStep (const DrumPattern& pattern, int lane) const
{
    const int patternTicks = DrumPattern::numSteps * pattern.getStepLengthTicks();

    const auto beats = edit.tempoSequence.toBeats (edit.getTransport().getPosition()).inBeats();
    // Wrapped, because the transport only loops once update() has been called.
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

PatternPlayback::UpdateResult PatternPlayback::update (const DrumPattern& pattern)
{
    JUCE_ASSERT_MESSAGE_THREAD

    edit.ensureNumberOfAudioTracks (DrumPattern::numLanes);
    const auto tracks = te::getAudioTracks (edit);

    if (tracks.size() < DrumPattern::numLanes)
        return { "Tracktion Engine could not create the drum tracks.", true };

    const auto loopEnd = tickToTime (edit, DrumPattern::numSteps * pattern.getStepLengthTicks());
    auto& transport = edit.getTransport();
    transport.setLoopRange ({ te::TimePosition(), loopEnd });
    transport.looping = true;

    juce::StringArray lanesWithoutSample, unreadableSamples;

    for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
    {
        const auto& info = pattern.getLane (lane);
        const auto file = samples[static_cast<size_t> (lane)];
        const auto length = file.existsAsFile() ? te::AudioFile (edit.engine, file).getLength() : 0.0;

        tracks[lane]->setName (info.name);

        for (int step = 0; step < DrumPattern::numSteps; ++step)
        {
            const auto& s = pattern.getStep (lane, step);
            auto& clip = clips[static_cast<size_t> (lane)][static_cast<size_t> (step)];

            if (s.enabled && length <= 0.0)
            {
                if (file == juce::File())
                    lanesWithoutSample.addIfNotAlreadyThere (info.name);
                else
                    unreadableSamples.addIfNotAlreadyThere (file.getFileName());
            }

            // A clip is kept where possible, so that hits already sounding are not interrupted.
            const bool isWanted = s.enabled && length > 0.0;

            if (clip != nullptr && (! isWanted || clip->getOriginalFile() != file))
            {
                clip->removeFromParent();
                clip = nullptr;
            }

            if (! isWanted)
                continue;

            const te::TimeRange time { tickToTime (edit, getStepTick (pattern, lane, step)),
                                       te::TimeDuration::fromSeconds (length) };

            if (clip == nullptr)
            {
                clip = tracks[lane]->insertWaveClip (juce::String (info.name) + " " + juce::String (step + 1),
                                                     file, { time, {} }, false);

                if (clip == nullptr)
                {
                    unreadableSamples.addIfNotAlreadyThere (file.getFileName());
                    continue;
                }

                clip->setUsesProxy (false);
            }
            else if (clip->getPosition().time != time)
            {
                clip->setPosition ({ time, {} });
            }

            clip->setGainDB (juce::Decibels::gainToDecibels (static_cast<float> (s.velocity) / 127.0f));
        }
    }

    // Builds the playback graph and opens the samples now. Otherwise that would happen
    // when Play is pressed, and the first hit would be cut short. Does nothing in an
    // Edit made for rendering.
    transport.ensureContextAllocated();

    if (! unreadableSamples.isEmpty())
        return { "Cannot read: " + unreadableSamples.joinIntoString (", "), true };

    if (! lanesWithoutSample.isEmpty())
        return { "Load a sample to hear: " + lanesWithoutSample.joinIntoString (", "), false };

    return {};
}
