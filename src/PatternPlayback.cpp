#include "PatternPlayback.h"
#include "BassPlugin.h"
#include "PianoPlugin.h"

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

    createInstrument (BeatProject::melodyChannel);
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

    if (BeatProject::playsNotes (channel))
        removeInstrument (channel);

    return juce::Result::ok();
}

bool PatternPlayback::restoreSample (int channel, const juce::File& file)
{
    JUCE_ASSERT_MESSAGE_THREAD

    samples[static_cast<size_t> (channel)] = file;

    if (BeatProject::playsNotes (channel))
        removeInstrument (channel);

    return file == juce::File() || isReadable (file);
}

bool PatternPlayback::isReadable (const juce::File& file) const
{
    const te::AudioFile audio (edit.engine, file);
    return file.existsAsFile() && audio.isValid() && audio.getLength() > 0.0;
}

bool PatternPlayback::playsGrandPiano (int channel) const
{
    return channel == BeatProject::pianoChannel && getSample (channel) == juce::File();
}

double PatternPlayback::getReleaseSeconds (int channel) const
{
    return playsGrandPiano (channel) ? PianoPlugin::releaseSeconds : 0.25;
}

void PatternPlayback::removeInstrument (int channel)
{
    auto& player = getPlayer (channel);
    player.isSoundMissing = false;

    if (player.instrument != nullptr)
        player.instrument->deleteFromParent();

    player.instrument = nullptr;
}

void PatternPlayback::createInstrument (int channel)
{
    removeInstrument (channel);
    auto* track = getTrack (channel);
    auto& player = getPlayer (channel);

    if (track == nullptr || ! player.usesBuiltInInstrument)
        return;

    auto& manager = edit.engine.getPluginManager();

    if (playsGrandPiano (channel))
    {
        manager.createBuiltInType<PianoPlugin>();    // does nothing if it is known already
        player.instrument = edit.getPluginCache().createNewPlugin (PianoPlugin::xmlTypeName, {});

        if (auto* piano = dynamic_cast<PianoPlugin*> (player.instrument.get()))
        {
            if (grandPiano == nullptr)
                grandPiano = PianoSamples::load();

            player.isSoundMissing = grandPiano == nullptr;
            piano->setSamples (grandPiano);
        }
    }
    else
    {
        manager.createBuiltInType<BassPlugin>();
        player.instrument = edit.getPluginCache().createNewPlugin (BassPlugin::xmlTypeName, {});

        // Without a sample it plays its own sound. With an unreadable one it is silent, as drums are.
        if (auto* synth = dynamic_cast<BassPlugin*> (player.instrument.get()))
        {
            if (channel == BeatProject::leadChannel)
                synth->setSound (BassPlugin::Sound::bell);

            if (const auto file = getSample (channel); file != juce::File())
                synth->loadSample (file, channel == BeatProject::melodyChannel ? sampleRootNote : pianoSampleRootNote);
        }
    }

    if (player.instrument != nullptr)
        track->pluginList.insertPlugin (player.instrument, 0, nullptr);
}

void PatternPlayback::prepareInstrument (int channel)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (const auto& player = getPlayer (channel); player.usesBuiltInInstrument && player.instrument == nullptr)
        createInstrument (channel);
}

void PatternPlayback::setBuiltInInstrumentEnabled (int channel, bool enabled)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (std::exchange (getPlayer (channel).usesBuiltInInstrument, enabled) == enabled)
        return;

    // The grand piano waits until it is needed.
    if (enabled && ! playsGrandPiano (channel))
        createInstrument (channel);
    else
        removeInstrument (channel);
}

void PatternPlayback::audition (int channel, int note, int velocity)
{
    JUCE_ASSERT_MESSAGE_THREAD

    prepareInstrument (channel);

    if (auto* track = getTrack (channel))
        track->playGuideNote (note, te::MidiChannel (1), velocity, true, true);
}

void PatternPlayback::stopAudition()
{
    JUCE_ASSERT_MESSAGE_THREAD

    for (int channel = BeatProject::melodyChannel; channel < BeatProject::numChannels; ++channel)
        if (auto* track = getTrack (channel))
            track->turnOffGuideNotes();
}

void PatternPlayback::updateNoteClip (int channel, const std::vector<MelodyNote>& notes, te::TimePosition loopEnd)
{
    auto& [clip, clipNotes, instrument, usesBuiltInInstrument, isSoundMissing] = getPlayer (channel);

    if (notes.empty())
    {
        if (clip != nullptr)
            clip->removeFromParent();

        clip = nullptr;
        return;
    }

    prepareInstrument (channel);
    const te::TimeRange time { te::TimePosition(), loopEnd };

    if (clip == nullptr)
    {
        clip = getTrack (channel)->insertMIDIClip (BeatProject::getChannelName (channel), time, nullptr);
        clipNotes.clear();

        if (clip == nullptr)
            return;
    }
    else if (clip->getPosition().time != time)
    {
        clip->setPosition ({ time, {} });
    }

    if (notes == clipNotes)
        return;

    auto& sequence = clip->getSequence();
    sequence.clear (nullptr);

    for (const auto& n : notes)
        sequence.addNote (n.note, te::BeatPosition::fromBeats (static_cast<double> (n.startTick) / ticksPerQuarterNote),
                          te::BeatDuration::fromBeats (static_cast<double> (n.lengthTicks) / ticksPerQuarterNote),
                          n.velocity, 0, nullptr);

    addGlides (sequence, notes);
    clipNotes = notes;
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

    bool isPianoMissing = false;

    for (int channel = BeatProject::melodyChannel; channel < BeatProject::numChannels; ++channel)
    {
        const auto& notes = sequence.getNotes (channel);
        const auto file = getSample (channel);

        tracks[channel]->setName (BeatProject::getChannelName (channel));
        updateNoteClip (channel, notes, loopEnd);

        if (notes.empty() || ! getPlayer (channel).usesBuiltInInstrument)
            continue;

        isPianoMissing = isPianoMissing || getPlayer (channel).isSoundMissing;

        if (file != juce::File() && ! isReadable (file))
            unreadableSamples.addIfNotAlreadyThere (file.getFileName());
    }

    // Builds the playback graph and opens the samples now. Otherwise that would happen
    // when Play is pressed, and the first hit would be cut short. Does nothing in an
    // Edit made for rendering.
    transport.ensureContextAllocated();

    if (! unreadableSamples.isEmpty())
        return { "Cannot read: " + unreadableSamples.joinIntoString (", "), true };

    if (isPianoMissing)
        return { "The sounds of the grand piano are missing. The instruments folder has to be next to the app.", true };

    if (! lanesWithoutSample.isEmpty())
        return { "Load a sample to hear: " + lanesWithoutSample.joinIntoString (", "), false };

    return {};
}
