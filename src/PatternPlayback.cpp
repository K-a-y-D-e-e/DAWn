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

    /** The notes inside the loop, in order. A note ends where the next one of the same
        pitch starts, because MIDI cannot hold a key down twice.
    */
    std::vector<MelodyNote> getPlayableNotes (const Melody& melody, int loopTicks)
    {
        std::vector<MelodyNote> notes;

        for (auto note : melody.notes)
        {
            if (note.startTick >= loopTicks)
                continue;

            note.lengthTicks = juce::jmin (note.lengthTicks, loopTicks - note.startTick);

            // Two notes on top of each other sound once.
            if (std::any_of (notes.begin(), notes.end(), [&note] (const auto& n) { return n.note == note.note && n.startTick == note.startTick; }))
                continue;

            for (const auto& other : melody.notes)
                if (other.note == note.note && other.startTick > note.startTick)
                    note.lengthTicks = juce::jmin (note.lengthTicks, other.startTick - note.startTick);

            notes.push_back (note);
        }

        std::stable_sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b) { return a.startTick < b.startTick; });
        return notes;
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
    edit.ensureNumberOfAudioTracks (BeatProject::numChannels);

    for (auto* track : te::getAudioTracks (edit))
        if (track->getVolumePlugin() == nullptr)
            track->pluginList.addDefaultTrackPlugins (false);

    createMelodyInstrument();
}

te::AudioTrack* PatternPlayback::getTrack (int channel) const
{
    return te::getAudioTracks (edit)[channel];   // null if out of range
}

void PatternPlayback::setVolumeDb (int channel, float decibels)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (auto* track = getTrack (channel))
        if (auto* volume = track->getVolumePlugin())
            volume->setVolumeDb (decibels);
}

void PatternPlayback::setPan (int channel, float pan)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (auto* track = getTrack (channel))
        if (auto* volume = track->getVolumePlugin())
            volume->setPan (pan);
}

void PatternPlayback::setMuted (int channel, bool muted)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (auto* track = getTrack (channel))
        track->setMute (muted);
}

void PatternPlayback::setSoloed (int channel, bool soloed)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (auto* track = getTrack (channel))
        track->setSolo (soloed);
}

int PatternPlayback::getPlayingTick (const DrumPattern& pattern, const Melody& melody) const
{
    const auto beats = edit.tempoSequence.toBeats (edit.getTransport().getPosition()).inBeats();

    // Wrapped, because the transport only loops once update() has been called.
    return static_cast<int> (beats * ticksPerQuarterNote) % (melody.bars * pattern.getLengthTicks());
}

int PatternPlayback::getPlayingStep (const DrumPattern& pattern, int lane) const
{
    const int tick = getPlayingTick (pattern, {});

    int playing = -1;

    for (int step = 0; step < DrumPattern::numSteps; ++step)
        if (getStepTick (pattern, lane, step) <= tick)
            playing = step;

    return playing;
}

juce::Result PatternPlayback::setSample (int channel, const juce::File& file)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (! file.hasFileExtension ("wav"))
        return juce::Result::fail ("Choose a .wav file.");

    if (! isReadable (file))
        return juce::Result::fail (file.getFileName() + " is not a readable audio file.");

    samples[static_cast<size_t> (channel)] = file;

    if (channel == BeatProject::melodyChannel)
        createMelodyInstrument();

    return juce::Result::ok();
}

bool PatternPlayback::restoreSample (int channel, const juce::File& file)
{
    JUCE_ASSERT_MESSAGE_THREAD

    samples[static_cast<size_t> (channel)] = file;

    if (channel == BeatProject::melodyChannel)
        createMelodyInstrument();

    return file == juce::File() || isReadable (file);
}

bool PatternPlayback::isReadable (const juce::File& file) const
{
    const te::AudioFile audio (edit.engine, file);
    return file.existsAsFile() && audio.isValid() && audio.getLength() > 0.0;
}

void PatternPlayback::createMelodyInstrument()
{
    auto* track = getTrack (BeatProject::melodyChannel);

    if (track == nullptr)
        return;

    if (melodyInstrument != nullptr)
        melodyInstrument->deleteFromParent();

    const auto file = samples[BeatProject::melodyChannel];
    auto& plugins = edit.getPluginCache();

    if (file == juce::File())
    {
        // A plain sine that starts quickly and stops with the note.
        melodyInstrument = plugins.createNewPlugin (te::FourOscPlugin::xmlTypeName, {});

        if (auto* synth = dynamic_cast<te::FourOscPlugin*> (melodyInstrument.get()))
        {
            synth->ampAttack->setParameter (0.003f, juce::dontSendNotification);
            synth->ampDecay->setParameter (0.4f, juce::dontSendNotification);
            synth->ampSustain->setParameter (70.0f, juce::dontSendNotification);
            synth->ampRelease->setParameter (0.05f, juce::dontSendNotification);
        }
    }
    else
    {
        melodyInstrument = plugins.createNewPlugin (te::SamplerPlugin::xmlTypeName, {});

        if (auto* sampler = dynamic_cast<te::SamplerPlugin*> (melodyInstrument.get()); sampler != nullptr && isReadable (file))
        {
            sampler->addSound (file.getFullPathName(), file.getFileNameWithoutExtension(), 0.0, 0.0, 0.0f);
            sampler->setSoundParams (0, sampleRootNote, 0, 127);
            sampler->flushPendingUpdates();
        }
    }

    if (melodyInstrument != nullptr)
        track->pluginList.insertPlugin (melodyInstrument, 0, nullptr);
}

void PatternPlayback::audition (int note, int velocity)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (auto* track = getTrack (BeatProject::melodyChannel))
        track->playGuideNote (note, te::MidiChannel (1), velocity, true, true);
}

void PatternPlayback::stopAudition()
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (auto* track = getTrack (BeatProject::melodyChannel))
        track->turnOffGuideNotes();
}

void PatternPlayback::updateMelodyClip (std::vector<MelodyNote> notes, te::TimePosition loopEnd)
{
    if (notes.empty())
    {
        if (melodyClip != nullptr)
            melodyClip->removeFromParent();

        melodyClip = nullptr;
        return;
    }

    const te::TimeRange time { te::TimePosition(), loopEnd };

    if (melodyClip == nullptr)
    {
        melodyClip = getTrack (BeatProject::melodyChannel)->insertMIDIClip (BeatProject::melodyChannelName, time, nullptr);
        melodyClipNotes.clear();

        if (melodyClip == nullptr)
            return;
    }
    else if (melodyClip->getPosition().time != time)
    {
        melodyClip->setPosition ({ time, {} });
    }

    if (notes == melodyClipNotes)
        return;

    auto& sequence = melodyClip->getSequence();
    sequence.clear (nullptr);

    for (const auto& n : notes)
        sequence.addNote (n.note, te::BeatPosition::fromBeats (static_cast<double> (n.startTick) / ticksPerQuarterNote),
                          te::BeatDuration::fromBeats (static_cast<double> (n.lengthTicks) / ticksPerQuarterNote),
                          n.velocity, 0, nullptr);

    melodyClipNotes = std::move (notes);
}

PatternPlayback::UpdateResult PatternPlayback::update (const DrumPattern& pattern, const Melody& melody)
{
    JUCE_ASSERT_MESSAGE_THREAD
    jassert (melody.bars >= 1 && melody.bars <= Melody::maxBars);

    edit.ensureNumberOfAudioTracks (BeatProject::numChannels);
    const auto tracks = te::getAudioTracks (edit);

    if (tracks.size() < BeatProject::numChannels)
        return { "Tracktion Engine could not create the tracks.", true };

    const int patternTicks = pattern.getLengthTicks();
    const auto loopEnd = tickToTime (edit, melody.bars * patternTicks);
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

            if (s.enabled && length <= 0.0)
            {
                if (file == juce::File())
                    lanesWithoutSample.addIfNotAlreadyThere (info.name);
                else
                    unreadableSamples.addIfNotAlreadyThere (file.getFileName());
            }

            for (int bar = 0; bar < Melody::maxBars; ++bar)
            {
                auto& clip = clips[static_cast<size_t> (bar)][static_cast<size_t> (lane)][static_cast<size_t> (step)];

                // A clip is kept where possible, so that hits already sounding are not interrupted.
                const bool isWanted = s.enabled && length > 0.0 && bar < melody.bars;

                if (clip != nullptr && (! isWanted || clip->getOriginalFile() != file))
                {
                    clip->removeFromParent();
                    clip = nullptr;
                }

                if (! isWanted)
                    continue;

                const te::TimeRange time { tickToTime (edit, bar * patternTicks + getStepTick (pattern, lane, step)),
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
    }

    const auto notes = getPlayableNotes (melody, melody.bars * patternTicks);
    const auto melodySample = samples[BeatProject::melodyChannel];

    if (! notes.empty() && melodySample != juce::File() && ! isReadable (melodySample))
        unreadableSamples.addIfNotAlreadyThere (melodySample.getFileName());

    tracks[BeatProject::melodyChannel]->setName (BeatProject::melodyChannelName);
    updateMelodyClip (notes, loopEnd);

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
