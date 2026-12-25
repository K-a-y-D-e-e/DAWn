#include "CoProducerClient.h"
#include "PatternSerializer.h"
#include "ProjectSerializer.h"

namespace
{
    constexpr int maxAnswerBytes = 32 * 1024 * 1024;
    constexpr int startTimeoutMs = 30000;       // the first start on Windows is slow
    constexpr int healthTimeoutMs = 3000;
    constexpr auto idleExitSeconds = "900";     // it is started again when it is needed

    constexpr auto setupAdvice = "Install the app again. If you built it yourself, run setup.bat in the ai_backend folder.";

    juce::Result fail (const juce::String& message)    { return juce::Result::fail (message); }

    juce::var makeRequest (const juce::String& schema)
    {
        auto* object = new juce::DynamicObject();
        object->setProperty ("schema", schema);
        object->setProperty ("version", 1);
        return juce::var (object);
    }

    juce::String toKeyName (const juce::var& key)    { return key["root"].toString() + " " + key["mode"].toString(); }
}

CoProducerClient::CoProducerClient()  : CoProducerClient (Options()) {}

CoProducerClient::CoProducerClient (Options o)  : Thread ("Co-producer"), options (std::move (o)) {}

CoProducerClient::~CoProducerClient()
{
    cancel();

    if (service != nullptr)
        service->kill();
}

juce::StringArray CoProducerClient::getDefaultLaunchCommand()
{
    // The first is made by setup.bat, and the second is part of the installed app.
   #if JUCE_WINDOWS
    constexpr const char* pythons[] { ".venv/Scripts/python.exe", "python/python.exe" };
   #else
    constexpr const char* pythons[] { ".venv/bin/python", "python/bin/python" };
   #endif

    // Installed, the service is next to the program. After a build, the program is somewhere below the repository.
    for (auto folder = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();;
         folder = folder.getParentDirectory())
    {
        const auto backend = folder.getChildFile ("ai_backend");

        if (backend.getChildFile ("__main__.py").existsAsFile())
            for (const auto* python : pythons)
                if (const auto file = backend.getChildFile (python); file.existsAsFile())
                    return { file.getFullPathName(), backend.getFullPathName() };

        if (folder.isRoot())
            return {};
    }
}

void CoProducerClient::requestBeat (const juce::String& prompt, const juce::String& engine,
                                    std::function<void (const juce::Result&, const GeneratedBeat&)> onFinished)
{
    const auto request = makeRequest ("ai-daw.beat-request");
    request.getDynamicObject()->setProperty ("prompt", prompt);
    request.getDynamicObject()->setProperty ("engine", engine);

    send ("/v1/beats", request, options.answerTimeoutMs, [onFinished = std::move (onFinished)] (const Response& answer)
    {
        GeneratedBeat beat;
        onFinished (answer.result.failed() ? answer.result : readBeat (answer.body, beat), beat);
    });
}

void CoProducerClient::requestAnalysis (const juce::File& file,
                                        std::function<void (const juce::Result&, const ReferenceAnalysis&)> onFinished)
{
    const auto request = makeRequest ("ai-daw.analysis-request");
    request.getDynamicObject()->setProperty ("path", file.getFullPathName());

    send ("/v1/analyses", request, options.analysisTimeoutMs, [onFinished = std::move (onFinished)] (const Response& answer)
    {
        ReferenceAnalysis analysis;
        onFinished (answer.result.failed() ? answer.result : readAnalysis (answer.body, analysis), analysis);
    });
}

juce::Result CoProducerClient::readAnalysis (const juce::var& source, ReferenceAnalysis& destination)
{
    const auto invalid = fail ("The co-producer's analysis is not valid. Restart the app after an update.");

    if (source["schema"] != juce::var ("ai-daw.analysis") || source["version"] != juce::var (1))
        return invalid;

    ReferenceAnalysis analysis;
    const double tempo = source["tempo_bpm"];
    const auto* keys = source["keys"].getArray();
    const auto* chords = source["chords"].getArray();

    if (! (tempo >= BeatProject::minTempoBpm && tempo <= BeatProject::maxTempoBpm) || keys == nullptr || keys->isEmpty() || chords == nullptr
         || PatternSerializer::fromVar (source["groove"], analysis.groove).failed())
        return invalid;

    analysis.tempoBpm = tempo;
    analysis.isTempoSteady = static_cast<double> (source["tempo_steadiness"]) >= 0.5;

    for (const auto& guess : *keys)
        analysis.keys.add (toKeyName (guess["key"]));

    for (const auto& chord : *chords)
        analysis.chords.add (chord["name"].toString());

    destination = std::move (analysis);
    return juce::Result::ok();
}

juce::Result CoProducerClient::readBeat (const juce::var& source, GeneratedBeat& destination)
{
    if (source["schema"] != juce::var ("ai-daw.beat") || source["version"] != juce::var (1))
        return fail ("The co-producer sent something else than a beat. Restart the app after an update.");

    // The rest is the same as in a project file.
    BeatProject project;

    if (const auto result = ProjectSerializer::readArrangement (source, project); result.failed())
        return fail ("The co-producer's beat is not valid. " + result.getErrorMessage());

    GeneratedBeat beat;
    beat.name = source["name"].toString();
    beat.hasModelDrums = source["engine"] == juce::var ("model");
    beat.key = toKeyName (source["key"]);
    beat.tempoBpm = project.tempoBpm;
    beat.patterns = std::move (project.patterns);
    beat.playlist = std::move (project.playlist);
    destination = std::move (beat);
    return juce::Result::ok();
}

void CoProducerClient::send (const juce::String& path, const juce::var& body, int timeoutMs, Callback newCallback)
{
    JUCE_ASSERT_MESSAGE_THREAD

    cancel();
    requestPath = path;
    requestBody = juce::JSON::toString (body, true);
    requestTimeoutMs = timeoutMs;
    callback = std::move (newCallback);
    startThread();
}

void CoProducerClient::cancel()
{
    JUCE_ASSERT_MESSAGE_THREAD

    stopThread (10000);    // every wait below ends much sooner
    cancelPendingUpdate();
    callback = nullptr;
}

void CoProducerClient::handleAsyncUpdate()
{
    stopThread (-1);    // it has nothing left to do

    // Cleared first, so that the callback can make another request.
    if (const auto finished = std::exchange (callback, nullptr))
        finished (std::exchange (response, {}));
}

void CoProducerClient::run()
{
    if (const auto result = makeSureServiceRuns(); result.failed())
        response = { result, {} };
    else
        response = exchange ("POST", requestPath, requestBody, requestTimeoutMs);

    if (! threadShouldExit())
        triggerAsyncUpdate();
}

juce::Result CoProducerClient::makeSureServiceRuns()
{
    const auto isHealthy = [this]
    {
        const auto answer = exchange ("GET", "/v1/health", {}, healthTimeoutMs);
        return answer.result.wasOk() && answer.body["schema"] == juce::var ("ai-daw.health");
    };

    if (isHealthy())
        return juce::Result::ok();

    if (options.launchCommand.isEmpty())
        return fail (juce::String ("The co-producer is not set up yet. ") + setupAdvice);

    auto command = options.launchCommand;
    command.addArray ({ "--port", juce::String (options.port), "--idle-exit", idleExitSeconds });
    service = std::make_unique<juce::ChildProcess>();

    if (! service->start (command, 0))
        return fail (juce::String ("The co-producer could not be started. ") + setupAdvice);

    for (const auto start = juce::Time::getMillisecondCounter(); juce::Time::getMillisecondCounter() - start < startTimeoutMs;)
    {
        if (wait (200) || threadShouldExit())
            return fail ("Cancelled");

        if (isHealthy())
            return juce::Result::ok();

        if (! service->isRunning())
            return fail (juce::String ("The co-producer stopped while it was starting. ") + setupAdvice);
    }

    return fail ("The co-producer did not start in time. Try again.");
}

CoProducerClient::Response CoProducerClient::exchange (const juce::String& method, const juce::String& path,
                                                       const juce::String& body, int timeoutMs)
{
    juce::StreamingSocket socket;

    if (! socket.connect ("127.0.0.1", options.port, 1000))
        return { fail ("The co-producer is not running."), {} };

    const auto numBodyBytes = static_cast<int> (body.getNumBytesAsUTF8());
    const auto request = method + " " + path + " HTTP/1.1\r\n"
                         "Host: 127.0.0.1\r\n"
                         "X-AI-DAW: 1\r\n"
                         "Content-Type: application/json\r\n"
                         "Content-Length: " + juce::String (numBodyBytes) + "\r\n"
                         "Connection: close\r\n\r\n" + body;
    const auto numBytes = static_cast<int> (request.getNumBytesAsUTF8());

    if (socket.write (request.toRawUTF8(), numBytes) != numBytes)
        return { fail ("The co-producer stopped answering. Try again."), {} };

    // The service closes the connection after its answer.
    juce::MemoryOutputStream received;
    char buffer[8192];

    for (const auto start = juce::Time::getMillisecondCounter();;)
    {
        if (threadShouldExit())
            return { fail ("Cancelled"), {} };

        const int ready = socket.waitUntilReady (true, 100);

        if (ready > 0)
        {
            const int numRead = socket.read (buffer, sizeof (buffer), false);

            if (numRead <= 0)
                break;

            received.write (buffer, static_cast<size_t> (numRead));

            if (received.getDataSize() > maxAnswerBytes)
                return { fail ("The co-producer's answer is too long."), {} };
        }
        else if (ready < 0 || juce::Time::getMillisecondCounter() - start > static_cast<juce::uint32> (timeoutMs))
        {
            return { fail ("The co-producer took too long to answer. Try again."), {} };
        }
    }

    const auto text = received.toUTF8();
    const auto status = text.fromFirstOccurrenceOf (" ", false, false).getIntValue();
    Response answer;

    if (! text.startsWith ("HTTP/1.") || PatternSerializer::parseObject (text.fromFirstOccurrenceOf ("\r\n\r\n", false, false), answer.body).failed())
        return { fail ("The co-producer's answer was cut short. Try again."), {} };

    if (status != 200)
    {
        const auto message = answer.body["message"].toString();
        return { fail (message.isNotEmpty() ? message : "The co-producer had a problem."), {} };
    }

    return answer;
}
