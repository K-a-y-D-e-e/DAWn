#pragma once

#include <JuceHeader.h>
#include "GeneratedBeat.h"
#include "ReferenceAnalysis.h"

/** Talks to the Python service in ai_backend/, and starts it when it is needed.

    The service runs on this computer, so this is plain HTTP to 127.0.0.1. Everything slow
    happens on a background thread. Use this class from the message thread, which also gets
    the answers.
*/
class CoProducerClient  : private juce::Thread,
                          private juce::AsyncUpdater
{
public:
    static constexpr int defaultPort = 47830;

    struct Options
    {
        int port = defaultPort;
        juce::StringArray launchCommand = getDefaultLaunchCommand();    // empty if the service is not set up
        int answerTimeoutMs = 400000;      // a language model may think for minutes, and try twice
        int analysisTimeoutMs = 40 * 60 * 1000;    // separating the instruments is very slow without a graphics card
    };

    CoProducerClient();
    explicit CoProducerClient (Options);
    ~CoProducerClient() override;

    // Only one request runs at a time, and a new one replaces it.
    void requestBeat (const juce::String& prompt, const juce::String& engine,
                      std::function<void (const juce::Result&, const GeneratedBeat&)> onFinished);

    /** Asks what a track is like. The service reads the file itself. */
    void requestAnalysis (const juce::File&, std::function<void (const juce::Result&, const ReferenceAnalysis&)> onFinished);

    /** Drops the current request, whose callback is then not called. */
    void cancel();

    bool isBusy() const                       { return callback != nullptr; }

    /** Reads an "ai-daw.beat" document. All-or-nothing, as for a project file. */
    static juce::Result readBeat (const juce::var&, GeneratedBeat& destination);

    /** Reads an "ai-daw.analysis" document. All-or-nothing. */
    static juce::Result readAnalysis (const juce::var&, ReferenceAnalysis& destination);

    /** The command that starts the service of this repository, if it has been set up. */
    static juce::StringArray getDefaultLaunchCommand();

private:
    struct Response
    {
        juce::Result result { juce::Result::ok() };
        juce::var body;
    };

    using Callback = std::function<void (const Response&)>;

    void send (const juce::String& path, const juce::var& body, int timeoutMs, Callback);
    void run() override;
    void handleAsyncUpdate() override;

    juce::Result makeSureServiceRuns();
    Response exchange (const juce::String& method, const juce::String& path, const juce::String& body, int timeoutMs);

    const Options options;
    std::unique_ptr<juce::ChildProcess> service;

    // Set before the thread starts, and read after it has finished.
    juce::String requestPath, requestBody;
    int requestTimeoutMs = 0;
    Response response;
    Callback callback;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CoProducerClient)
};
