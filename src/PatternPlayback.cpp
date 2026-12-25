#include "PatternPlayback.h"
#include "BassPlugin.h"

namespace te = tracktion;

namespace
{
    te::TimePosition tickToTime (te::Edit& edit, int tick)
    {
        const auto beats = static_cast<double> (tick) / PatternPlayback::ticksPerQuarterNote;
        return edit.tempoSequence.toTime (te::BeatPosition::fromBeats (beats));
    }

    /** Writes the glides as movements of the pitch wheel. The wheel belongs to the whole
        channel, so a glide ends early if another note starts.
    */
    void addGlides (te::MidiList& sequence, const std::vector<MelodyNote>& notes)
    {
        constexpr int stepTicks = 10, centre = 8192;

        if (std::none_of (notes.begin(), notes.end(), [] (const auto& n) { return n.glideSemitones != 0; }))
            return;

        const auto add = [&sequence] (int tick, double semitones)
        {
            const int value = centre + juce::roundToInt (semitones / BassPlugin::bendRangeSemitones * centre);
            sequence.addControllerEvent (te::BeatPosition::fromBeats (static_cast<double> (tick) / PatternPlayback::ticksPerQuarterNote),
                                         te::MidiControllerEvent::pitchWheelType, juce::jlimit (0, 16383, value), nullptr);
        };

        for (size_t i = 0; i < notes.size(); ++i)
        {
            const auto& note = notes[i];

            if (i == 0 || notes[i - 1].startTick != note.startTick)
                add (note.startTick, 0.0);

            if (note.glideSemitones == 0)
                continue;

            const auto next = std::find_if (notes.begin() + static_cast<std::ptrdiff_t> (i), notes.end(),
                                            [&note] (const auto& n) { return n.startTick > note.startTick; });
            const int end = next != notes.end() ? juce::jmin (note.getEndTick(), next->startTick) : note.getEndTick();
            const int glideStart = note.startTick + note.glideStartTick;

            for (int offset = juce::jmin (stepTicks, note.glideLengthTicks); glideStart + offset < end;
                 offset = juce::jmin (offset + stepTicks, note.glideLengthTicks))
            {
                const auto progress = note.glideLengthTicks > 0 ? static_cast<double> (offset) / note.glideLengthTicks : 1.0;
                add (glideStart + offset, progress * note.glideSemitones);

                if (offset == note.glideLengthTicks)
                    break;
            }
        }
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

void PatternPlayback::setMasterVolumeDb (float decibels)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (auto volume = edit.getMasterVolumePlugin())
        volume->setVolumeDb (decibels);
}

LevelReading PatternPlayback::getChannelLevel (int channel)
{
    JUCE_ASSERT_MESSAGE_THREAD

    auto* track = getTrack (channel);
    auto* meter = track != nullptr ? track->getLevelMeterPlugin() : nullptr;
    return channelLevels[static_cast<size_t> (channel)].read (meter != nullptr ? &meter->measurer : nullptr);
}

LevelReading PatternPlayback::getMasterLevel()
{
    JUCE_ASSERT_MESSAGE_THREAD

    auto* context = edit.getTransport().getCurrentPlaybackContext();
    return masterLevel.read (context != nullptr ? &context->masterLevels : nullptr);
}

void PatternPlayback::LevelReader::connect (te::LevelMeasurer* newMeasurer)
{
    if (auto* old = measurer.get())
        old->removeClient (client);

    measurer = newMeasurer;

    if (newMeasurer != nullptr)
    {
        client.reset();
        client.setNumChannelsUsed (2);    // allocates now, and not on the audio thread
        newMeasurer->addClient (client);
    }
}

LevelReading PatternPlayback::LevelReader::read (te::LevelMeasurer* current)
{
    if (measurer.get() != current)
        connect (current);

    if (current == nullptr)
        return {};

    const auto left = client.getAndClearAudioLevel (0).dB;
    return { left, client.getNumChannelsUsed() > 1 ? client.getAndClearAudioLevel (1).dB : left };
}

int PatternPlayback::getPlayingTick (int loopTicks) const
{
    const auto beats = edit.tempoSequence.toBeats (edit.getTransport().getPosition()).inBeats();

    // Wrapped, because the transport only loops once update() has been called.
    return static_cast<int> (beats * ticksPerQuarterNote) % juce::jmax (1, loopTicks);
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

    melodyInstrument = nullptr;

    if (! usesBuiltInInstrument)
        return;

    edit.engine.getPluginManager().createBuiltInType<BassPlugin>();    // does nothing if it is known already
    melodyInstrument = edit.getPluginCache().createNewPlugin (BassPlugin::xmlTypeName, {});

    // Without a sample it plays a sine. With an unreadable one it is silent, as drums are.
    if (auto* bass = dynamic_cast<BassPlugin*> (melodyInstrument.get()))
        if (const auto file = samples[BeatProject::melodyChannel]; file != juce::File())
            bass->loadSample (file, sampleRootNote);

    if (melodyInstrument != nullptr)
        track->pluginList.insertPlugin (melodyInstrument, 0, nullptr);
}

void PatternPlayback::setBuiltInInstrumentEnabled (bool enabled)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (std::exchange (usesBuiltInInstrument, enabled) != enabled)
        createMelodyInstrument();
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

void PatternPlayback::updateMelodyClip (const std::vector<MelodyNote>& notes, te::TimePosition loopEnd)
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

    addGlides (sequence, notes);
    melodyClipNotes = notes;
}

void PatternPlayback::updateHitClips (int lane, const std::vector<Sequence::Hit>& hits, double sampleLength,
                                      juce::StringArray& unreadableSamples)
{
    auto& track = *getTrack (lane);
    const auto file = samples[static_cast<size_t> (lane)];
    auto old = std::exchange (hitClips[static_cast<size_t> (lane)], {});
    auto& current = hitClips[static_cast<size_t> (lane)];

    if (sampleLength > 0.0)
        for (const auto& hit : hits)
            current.push_back ({ hit.tick, nullptr });

    bool hasNewClips = false;

    // Clips stay where they are if possible, so that hits already sounding are not interrupted.
    std::vector<tracktion::WaveAudioClip::Ptr> spare;
    size_t next = 0;

    for (auto& [tick, clip] : old)
    {
        while (next < current.size() && current[next].tick < tick)
            ++next;

        if (clip->getOriginalFile() != file)
            clip->removeFromParent();
        else if (next < current.size() && current[next].tick == tick)
            current[next].clip = clip;
        else
            spare.push_back (clip);
    }

    for (size_t i = 0; i < current.size(); ++i)
    {
        auto& clip = current[i].clip;
        const te::TimeRange time { tickToTime (edit, current[i].tick), te::TimeDuration::fromSeconds (sampleLength) };

        if (clip == nullptr && ! spare.empty())
        {
            clip = spare.back();
            spare.pop_back();
        }

        if (clip == nullptr)
        {
            clip = track.insertWaveClip (track.getName(), file, { time, {} }, false);

            if (clip == nullptr)
            {
                unreadableSamples.addIfNotAlreadyThere (file.getFileName());
                continue;
            }

            clip->setUsesProxy (false);
            hasNewClips = true;
        }
        else if (clip->getPosition().time != time)
        {
            clip->setPosition ({ time, {} });
        }

        clip->setGainDB (juce::Decibels::gainToDecibels (static_cast<float> (hits[i].velocity) / 127.0f));
    }

    for (auto& clip : spare)
        clip->removeFromParent();

    std::erase_if (current, [] (const auto& c) { return c.clip == nullptr; });

    if (! hasNewClips)
        return;

    // Tracktion keeps a track's plugins and output behind its clips, but adds new clips at the
    // end and sorts later by moving them one by one. That takes seconds for a long song, unless
    // the few others are moved instead.
    for (const auto& type : { te::IDs::PLUGIN, te::IDs::OUTPUTDEVICES })
    {
        juce::Array<juce::ValueTree> others;

        for (const auto& child : track.state)
            if (child.hasType (type))
                others.add (child);

        for (const auto& child : others)
            track.state.moveChild (track.state.indexOf (child), -1, nullptr);
    }
}

PatternPlayback::UpdateResult PatternPlayback::update (const Sequence& sequence)
{
    JUCE_ASSERT_MESSAGE_THREAD

    edit.ensureNumberOfAudioTracks (BeatProject::numChannels);
    const auto tracks = te::getAudioTracks (edit);

    if (tracks.size() < BeatProject::numChannels)
        return { "Tracktion Engine could not create the tracks.", true };

    // An empty song still needs a loop of some length.
    const auto loopEnd = tickToTime (edit, sequence.lengthTicks > 0 ? sequence.lengthTicks : PlaylistClip::ticksPerBar);
    auto& transport = edit.getTransport();
    transport.setLoopRange ({ te::TimePosition(), loopEnd });
    transport.looping = true;

    const DrumPattern names;
    juce::StringArray lanesWithoutSample, unreadableSamples;

    for (int lane = 0; lane < DrumPattern::numLanes; ++lane)
    {
        const juce::String name (names.getLane (lane).name);
        const auto& hits = sequence.hits[static_cast<size_t> (lane)];
        const auto file = samples[static_cast<size_t> (lane)];
        const auto length = file.existsAsFile() ? te::AudioFile (edit.engine, file).getLength() : 0.0;

        tracks[lane]->setName (name);

        if (! hits.empty() && length <= 0.0)
        {
            if (file == juce::File())
                lanesWithoutSample.add (name);
            else
                unreadableSamples.addIfNotAlreadyThere (file.getFileName());
        }

        updateHitClips (lane, hits, length, unreadableSamples);
    }

    const auto melodySample = samples[BeatProject::melodyChannel];

    if (usesBuiltInInstrument && ! sequence.notes.empty() && melodySample != juce::File() && ! isReadable (melodySample))
        unreadableSamples.addIfNotAlreadyThere (melodySample.getFileName());

    tracks[BeatProject::melodyChannel]->setName (BeatProject::melodyChannelName);
    updateMelodyClip (sequence.notes, loopEnd);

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
