#include "BassPlugin.h"

namespace te = tracktion;

namespace
{
    constexpr double longestSampleSeconds = 120.0;
    constexpr double bendSmoothingSeconds = 0.004;    // hides the steps of the pitch wheel

    // The sine starts and stops without a click, and settles after its attack.
    constexpr double sineAttackSeconds = 0.003, sineDecaySeconds = 0.075, sineReleaseSeconds = 0.05;
    constexpr float sineSustain = 0.7f;

    // The bell is one sine that bends another. It starts bright, and fades like a plucked string.
    constexpr double bellRatio = 4.0, bellBrightness = 1.6, bellBrightSeconds = 0.18, bellDecaySeconds = 0.9, bellReleaseSeconds = 0.2;
    constexpr float bellLevel = 0.6f;

    // The level at the lowest velocity, compared with the highest.
    constexpr float sineVelocityRangeDb = -40.0f, bellVelocityRangeDb = -20.0f, sampleVelocityRangeDb = -20.0f;

    // A sample has its own shape, and only needs a short fade when the note ends early.
    constexpr double sampleReleaseSeconds = 0.005;

    /** Third-order interpolation (Catmull-Rom) between p1 and p2. */
    float interpolate (float p0, float p1, float p2, float p3, float t)
    {
        return p1 + 0.5f * t * (p2 - p0 + t * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 + t * (3.0f * (p1 - p2) + p3 - p0)));
    }
}

BassPlugin::BassPlugin (te::PluginCreationInfo info)  : Plugin (info) {}

BassPlugin::~BassPlugin()
{
    notifyListenersOfDeletion();
}

bool BassPlugin::loadSample (const juce::File& file, int rootNote)
{
    JUCE_ASSERT_MESSAGE_THREAD
    jassert (getOwnerList() == nullptr);    // the audio thread may be using the old one

    usesSample = true;
    sampleRootNote = rootNote;
    sample.setSize (0, 0);

    const std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (file));

    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        return false;

    const auto length = static_cast<int> (juce::jmin (static_cast<double> (reader->lengthInSamples),
                                                      longestSampleSeconds * reader->sampleRate));
    sampleFileRate = reader->sampleRate;
    sample.setSize (juce::jlimit (1, 2, static_cast<int> (reader->numChannels)), length);
    return reader->read (&sample, 0, length, 0, true, true);
}

void BassPlugin::initialise (const te::PluginInitialisationInfo&)
{
    voices.fill ({});
    wheelSemitones = 0.0;
    hasWheelMoved = false;
}

BassPlugin::Voice* BassPlugin::getNewestVoice()
{
    Voice* newest = nullptr;

    for (auto& voice : voices)
        if (voice.stage == Voice::Stage::held && (newest == nullptr || voice.order > newest->order))
            newest = &voice;

    return newest;
}

void BassPlugin::startNote (int note, float velocity)
{
    releaseNotes (note);

    // A free voice, or else the oldest one.
    const auto voice = std::min_element (voices.begin(), voices.end(), [] (const auto& a, const auto& b)
    {
        const bool isAFree = a.stage == Voice::Stage::off, isBFree = b.stage == Voice::Stage::off;
        return isAFree != isBFree ? isAFree : a.order < b.order;
    });

    *voice = {};
    voice->stage = Voice::Stage::held;
    voice->note = note;
    voice->order = ++numStarted;
    voice->bend = voice->targetBend = wheelSemitones;
    hasWheelMoved = false;
    voice->gain = juce::Decibels::decibelsToGain ((usesSample ? sampleVelocityRangeDb : sound == Sound::bell ? bellVelocityRangeDb : sineVelocityRangeDb) * (1.0f - velocity));
    voice->increment = usesSample ? std::exp2 ((note - sampleRootNote) / 12.0) * sampleFileRate / sampleRate
                                  : juce::MidiMessage::getMidiNoteInHertz (note) / sampleRate;
}

void BassPlugin::releaseNotes (int note)
{
    for (auto& voice : voices)
    {
        if (voice.stage == Voice::Stage::held && (note < 0 || voice.note == note))
        {
            voice.level = getEnvelope (voice);
            voice.stage = Voice::Stage::released;
        }
    }
}

void BassPlugin::handleMidi (const juce::MidiMessage& message)
{
    if (message.isNoteOn())
    {
        startNote (message.getNoteNumber(), message.getFloatVelocity());
    }
    else if (message.isNoteOff())
    {
        releaseNotes (message.getNoteNumber());
    }
    else if (message.isPitchWheel())
    {
        wheelSemitones = (message.getPitchWheelValue() - 8192) / 8192.0 * bendRangeSemitones;
        hasWheelMoved = true;
    }
    else if (message.isAllNotesOff() || message.isAllSoundOff())
    {
        releaseNotes (-1);
    }
}

void BassPlugin::applyToBuffer (const te::PluginRenderContext& context)
{
    if (context.destBuffer == nullptr)
        return;

    te::clearChannels (*context.destBuffer, 2, -1, context.bufferStartSample, context.bufferNumSamples);
    int position = 0;

    if (context.bufferForMidiMessages != nullptr)
    {
        if (context.bufferForMidiMessages->isAllNotesOff)
        {
            releaseNotes (-1);
            wheelSemitones = 0.0;    // playback may have stopped during a glide
            hasWheelMoved = false;
        }

        for (const auto& message : *context.bufferForMidiMessages)
        {
            const int time = juce::jlimit (position, context.bufferNumSamples, juce::roundToInt (message.getTimeStamp() * sampleRate));
            render (*context.destBuffer, context.bufferStartSample + position, time - position);
            position = time;
            handleMidi (message);
        }
    }

    render (*context.destBuffer, context.bufferStartSample + position, context.bufferNumSamples - position);
}

void BassPlugin::render (juce::AudioBuffer<float>& buffer, int start, int numSamples)
{
    if (numSamples <= 0)
        return;

    // Only the last note glides. A wheel move at the very start of a note is meant for that
    // note, so it waits until here, and the notes before it keep their pitch.
    if (std::exchange (hasWheelMoved, false))
        if (auto* voice = getNewestVoice())
            voice->targetBend = wheelSemitones;

    for (auto& voice : voices)
        if (voice.stage != Voice::Stage::off)
            renderVoice (voice, buffer, start, numSamples);
}

float BassPlugin::getEnvelope (const Voice& voice) const
{
    if (voice.stage == Voice::Stage::released)
        return voice.level * static_cast<float> (voice.releaseLevel);

    if (usesSample)
        return 1.0f;

    if (voice.heldFor < sineAttackSeconds)
        return static_cast<float> (voice.heldFor / sineAttackSeconds);

    if (sound == Sound::bell)
        return static_cast<float> (std::exp ((sineAttackSeconds - voice.heldFor) / bellDecaySeconds));

    return sineSustain + (1.0f - sineSustain) * static_cast<float> (std::exp ((sineAttackSeconds - voice.heldFor) / sineDecaySeconds));
}

void BassPlugin::renderVoice (Voice& voice, juce::AudioBuffer<float>& buffer, int start, int numSamples) const
{
    const double seconds = 1.0 / sampleRate;
    const double releaseStep = seconds / (usesSample ? sampleReleaseSeconds : sound == Sound::bell ? bellReleaseSeconds : sineReleaseSeconds);
    const double smoothing = 1.0 - std::exp (-seconds / bendSmoothingSeconds);
    const int numOutputs = juce::jmin (2, buffer.getNumChannels());
    double ratio = std::exp2 (voice.bend / 12.0);

    for (int i = start; i < start + numSamples; ++i)
    {
        if (! juce::exactlyEqual (voice.bend, voice.targetBend))
        {
            voice.bend += (voice.targetBend - voice.bend) * smoothing;

            if (std::abs (voice.targetBend - voice.bend) < 0.0005)
                voice.bend = voice.targetBend;

            ratio = std::exp2 (voice.bend / 12.0);
        }

        const float gain = voice.gain * getEnvelope (voice);

        if (usesSample)
        {
            const auto index = static_cast<int> (voice.position);

            if (index >= sample.getNumSamples())
            {
                voice.stage = Voice::Stage::off;
                return;
            }

            const auto fraction = static_cast<float> (voice.position - index);

            for (int channel = 0; channel < numOutputs; ++channel)
            {
                const auto* data = sample.getReadPointer (juce::jmin (channel, sample.getNumChannels() - 1));
                const auto at = [&] (int n) { return n >= 0 && n < sample.getNumSamples() ? data[n] : 0.0f; };
                buffer.addSample (channel, i, gain * interpolate (index > 0 ? at (index - 1) : at (0), at (index), at (index + 1), at (index + 2), fraction));
            }

            voice.position += voice.increment * ratio;
        }
        else
        {
            const double phase = juce::MathConstants<double>::twoPi * voice.position;
            const auto value = sound == Sound::bell
                                 ? bellLevel * gain * static_cast<float> (std::sin (phase + bellBrightness * voice.gain * std::exp (-voice.heldFor / bellBrightSeconds) * std::sin (bellRatio * phase)))
                                 : gain * static_cast<float> (std::sin (phase));

            for (int channel = 0; channel < numOutputs; ++channel)
                buffer.addSample (channel, i, value);

            voice.position += voice.increment * ratio;
            voice.position -= std::floor (voice.position);
        }

        voice.heldFor += seconds;

        if (voice.stage == Voice::Stage::released && (voice.releaseLevel -= releaseStep) <= 0.0)
        {
            voice.stage = Voice::Stage::off;
            return;
        }
    }
}
