#include "PianoPlugin.h"

#include <future>

namespace te = tracktion;

namespace
{
    // Longer than any note of a beat is likely to be held. The whole piano takes about 200 MB.
    constexpr double longestSeconds = 10.0, fadeOutSeconds = 2.0;

    // The recordings start with up to 40 ms of near silence. They are cut to this long before the hammer is heard.
    constexpr double leadInSeconds = 0.004, fadeInSeconds = 0.002;
    constexpr float hammerLevel = 0.05f;    // compared with the peak

    // The dampers of a piano take a moment to silence its strings.
    constexpr double dampingSeconds = 0.08;
    constexpr float silence = 0.0001f;
    static_assert (PianoPlugin::releaseSeconds > dampingSeconds * 9.21);    // when damping reaches silence

    // Fills in the loudness between the recorded velocities, by about as much as they differ.
    constexpr float decibelsPerVelocity = 0.13f, decibelsPerVelocityBelowSoftest = 0.4f;

    // Leaves room for chords.
    constexpr float outputDb = -6.0f;

    juce::File findFolder()
    {
        return juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("instruments").getChildFile ("grand-piano");
    }

    bool read (const juce::File& file, int note, PianoSamples::Recording& result)
    {
        // Its own format object, because this runs on several threads.
        juce::OggVorbisAudioFormat format;
        auto stream = file.createInputStream();

        if (stream == nullptr)
            return false;

        const std::unique_ptr<juce::AudioFormatReader> reader (format.createReaderFor (stream.release(), true));

        if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0 || reader->numChannels != 2)
            return false;

        const auto toFrames = [&reader] (double seconds) { return juce::roundToInt (seconds * reader->sampleRate); };
        const auto length = static_cast<int> (juce::jmin (reader->lengthInSamples, static_cast<juce::int64> (toFrames (longestSeconds))));
        juce::AudioBuffer<float> audio (2, length);

        if (! reader->read (&audio, 0, length, 0, true, true))
            return false;

        const auto level = [&audio] (int frame) { return juce::jmax (std::abs (audio.getSample (0, frame)), std::abs (audio.getSample (1, frame))); };
        const float threshold = hammerLevel * audio.getMagnitude (0, length);
        int hammer = 0;

        while (hammer < length - 1 && level (hammer) < threshold)
            ++hammer;

        const int start = juce::jmax (0, hammer - toFrames (leadInSeconds));
        const int fadeOut = juce::jmin (toFrames (fadeOutSeconds), length - start);
        audio.applyGainRamp (start, juce::jmin (toFrames (fadeInSeconds), length - start), 0.0f, 1.0f);
        audio.applyGainRamp (length - fadeOut, fadeOut, 1.0f, 0.0f);

        result.numFrames = length - start;
        result.sampleRate = reader->sampleRate;
        result.note = note;
        result.audio.resize (static_cast<size_t> (result.numFrames) * 2);

        for (int i = 0; i < result.numFrames; ++i)
            for (int channel = 0; channel < 2; ++channel)
                result.audio[static_cast<size_t> (2 * i + channel)]
                    = static_cast<juce::int16> (juce::jlimit (-32767, 32767, juce::roundToInt (audio.getSample (channel, start + i) * 32767.0f)));

        return true;
    }

    /** Third-order interpolation (Catmull-Rom) between p1 and p2. */
    float interpolate (float p0, float p1, float p2, float p3, float t)
    {
        return p1 + 0.5f * t * (p2 - p0 + t * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 + t * (3.0f * (p1 - p2) + p3 - p0)));
    }
}

std::shared_ptr<const PianoSamples> PianoSamples::load()
{
    JUCE_ASSERT_MESSAGE_THREAD

    static std::weak_ptr<const PianoSamples> inMemory;

    if (auto existing = inMemory.lock())
        return existing;

    const auto folder = findFolder();
    const auto loaded = std::make_shared<PianoSamples>();
    constexpr int numRecordings = numRecordedNotes * static_cast<int> (layerVelocities.size());
    constexpr std::array<int, layerVelocities.size()> layerNames { 4, 8, 12, 15 };    // of the 16 that were recorded
    std::atomic<int> next { 0 };
    std::atomic<bool> isComplete { true };

    const auto readSome = [&]
    {
        for (int i = next++; i < numRecordings && isComplete; i = next++)
        {
            const auto layer = static_cast<size_t> (i / numRecordedNotes);
            const int index = i % numRecordedNotes, note = lowestNote + index * notesApart;
            const auto file = folder.getChildFile (juce::String (note).paddedLeft ('0', 3) + "-v" + juce::String (layerNames[layer]) + ".ogg");

            if (! read (file, note, loaded->recordings[layer][static_cast<size_t> (index)]))
                isComplete = false;
        }
    };

    std::vector<std::future<void>> workers;

    for (int i = juce::jlimit (1, 8, juce::SystemStats::getNumCpus()); --i >= 0;)
        workers.push_back (std::async (std::launch::async, readSome));

    for (auto& worker : workers)
        worker.wait();

    if (! isComplete)
        return nullptr;

    inMemory = loaded;
    return loaded;
}

const PianoSamples::Recording& PianoSamples::find (int note, int velocity, int& layer) const
{
    layer = 0;

    while (layer + 1 < static_cast<int> (layerVelocities.size())
            && 2 * velocity > layerVelocities[static_cast<size_t> (layer)] + layerVelocities[static_cast<size_t> (layer + 1)])
        ++layer;

    const int index = juce::jlimit (0, numRecordedNotes - 1, juce::roundToInt ((note - lowestNote) / static_cast<double> (notesApart)));
    return recordings[static_cast<size_t> (layer)][static_cast<size_t> (index)];
}

//==============================================================================
PianoPlugin::PianoPlugin (te::PluginCreationInfo info)  : Plugin (info) {}

PianoPlugin::~PianoPlugin()
{
    notifyListenersOfDeletion();
}

void PianoPlugin::setSamples (std::shared_ptr<const PianoSamples> newSamples)
{
    JUCE_ASSERT_MESSAGE_THREAD
    jassert (getOwnerList() == nullptr);    // the audio thread may be using the old ones
    samples = std::move (newSamples);
}

void PianoPlugin::initialise (const te::PluginInitialisationInfo&)
{
    voices.fill ({});
}

void PianoPlugin::startNote (int note, int velocity)
{
    releaseNotes (note);

    if (samples == nullptr)
        return;

    // A free voice, or else the oldest released one, or else the oldest one.
    const auto voice = std::min_element (voices.begin(), voices.end(), [] (const auto& a, const auto& b)
    {
        const bool isAUsed = a.recording != nullptr, isBUsed = b.recording != nullptr;

        if (isAUsed != isBUsed)       return isBUsed;
        if (a.isHeld != b.isHeld)     return b.isHeld;
        return a.order < b.order;
    });

    int layer = 0;
    const auto& recording = samples->find (note, velocity, layer);
    const int difference = velocity - PianoSamples::layerVelocities[static_cast<size_t> (layer)];
    const float slope = layer == 0 && difference < 0 ? decibelsPerVelocityBelowSoftest : decibelsPerVelocity;

    *voice = {};
    voice->recording = &recording;
    voice->note = note;
    voice->order = ++numStarted;
    voice->isHeld = true;
    voice->gain = juce::Decibels::decibelsToGain (outputDb + slope * static_cast<float> (difference)) / 32767.0f;
    voice->increment = std::exp2 ((note - recording.note) / 12.0) * recording.sampleRate / sampleRate;
}

void PianoPlugin::releaseNotes (int note)
{
    for (auto& voice : voices)
        if (note < 0 || voice.note == note)
            voice.isHeld = false;
}

void PianoPlugin::handleMidi (const juce::MidiMessage& message)
{
    if (message.isNoteOn())
        startNote (message.getNoteNumber(), message.getVelocity());
    else if (message.isNoteOff())
        releaseNotes (message.getNoteNumber());
    else if (message.isAllNotesOff() || message.isAllSoundOff())
        releaseNotes (-1);
}

void PianoPlugin::applyToBuffer (const te::PluginRenderContext& context)
{
    if (context.destBuffer == nullptr)
        return;

    te::clearChannels (*context.destBuffer, 2, -1, context.bufferStartSample, context.bufferNumSamples);
    int position = 0;

    if (context.bufferForMidiMessages != nullptr)
    {
        if (context.bufferForMidiMessages->isAllNotesOff)
            releaseNotes (-1);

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

void PianoPlugin::render (juce::AudioBuffer<float>& buffer, int start, int numSamples)
{
    if (numSamples <= 0)
        return;

    for (auto& voice : voices)
        if (voice.recording != nullptr)
            renderVoice (voice, buffer, start, numSamples);
}

void PianoPlugin::renderVoice (Voice& voice, juce::AudioBuffer<float>& buffer, int start, int numSamples) const
{
    const auto& recording = *voice.recording;
    const auto* data = recording.audio.data();
    const int lastFrame = recording.numFrames - 1;
    const int numOutputs = juce::jmin (2, buffer.getNumChannels());
    const float dampingStep = voice.isHeld ? 1.0f : static_cast<float> (std::exp (-1.0 / (dampingSeconds * sampleRate)));

    for (int i = start; i < start + numSamples; ++i)
    {
        const auto frame = static_cast<int> (voice.position);

        if (frame >= lastFrame || voice.damping < silence)
        {
            voice = {};
            return;
        }

        const auto fraction = static_cast<float> (voice.position - frame);
        const float gain = voice.gain * voice.damping;

        for (int channel = 0; channel < numOutputs; ++channel)
        {
            const auto at = [&] (int n) { return static_cast<float> (data[2 * juce::jlimit (0, lastFrame, n) + channel]); };
            buffer.addSample (channel, i, gain * interpolate (at (frame - 1), at (frame), at (frame + 1), at (frame + 2), fraction));
        }

        voice.position += voice.increment;
        voice.damping *= dampingStep;
    }
}
