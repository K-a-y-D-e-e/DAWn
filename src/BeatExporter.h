#pragma once

#include <JuceHeader.h>
#include "PluginRack.h"

struct ExportOptions
{
    bool wholeSong = false;         // the playlist, instead of one pattern
    int patternIndex = 0;
    int repeats = 4;                // how many times the pattern plays; a song plays once
    double sampleRate = 48000.0;
    bool letTailsRingOut = true;    // false cuts at the bar line, for a file that loops
    bool includeStems = false;      // one extra file for each audible channel
};

/** Renders a beat to 24-bit stereo WAV files on a background thread.

    It renders a private copy of the beat, so playback and editing can continue. The
    master matches what is heard, including the engine's master volume. Stems have the
    same length and level as the master, so together they add up to it. They leave out the
    master's effects, which would act differently on each stem than on the whole mix.

    Use from the message thread only.
*/
class BeatExporter  : private juce::AsyncUpdater
{
public:
    explicit BeatExporter (tracktion::Engine&);
    ~BeatExporter() override;

    struct Outcome
    {
        juce::Result result = juce::Result::ok();
        juce::Array<juce::File> files;      // everything that was written
        juce::Array<juce::File> clipped;    // the ones that reach full scale
    };

    /** Fails if there is nothing to hear, a sample cannot be read, a plugin is missing or an export is running.
        Otherwise the callback is called once on the message thread, unless cancelled.
    */
    juce::Result start (const BeatProject&, const juce::File& masterFile, const ExportOptions&,
                        std::function<void (const Outcome&)> onFinished);

    void cancel();

    bool isRunning() const                                { return ! jobs.empty(); }
    float getProgress() const;

    /** The stem files that an export of this beat writes besides the master. */
    static juce::Array<juce::File> getStemFiles (const BeatProject&, const juce::File& masterFile, const ExportOptions&);

private:
    struct Job
    {
        juce::File destination;
        juce::BigInteger tracks;    // none means all
    };

    void startNextJob();
    void finish (const juce::Result&);
    void handleAsyncUpdate() override;

    tracktion::Engine& engine;
    std::unique_ptr<tracktion::Edit> edit;
    std::unique_ptr<PatternPlayback> playback;    // these two are deleted before the Edit
    std::unique_ptr<PluginRack> plugins;
    tracktion::TimeDuration length;
    double sampleRate = 0.0;

    std::vector<Job> jobs;
    size_t currentJob = 0;
    std::unique_ptr<juce::TemporaryFile> temporaryFile;   // replaces the destination on success
    juce::String renderError;                             // written by the render thread before it triggers the update
    std::shared_ptr<tracktion::EditRenderer::Handle> render;
    std::function<void (const Outcome&)> callback;
    Outcome outcome;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BeatExporter)
};
