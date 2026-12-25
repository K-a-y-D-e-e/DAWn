#include "TestHelpers.h"
#include "CoProducerClient.h"
#include "PatternSerializer.h"
#include "ProjectSerializer.h"
#include "Sequence.h"

namespace
{
    /** Gives one fixed answer to each request, and remembers what was asked. */
    class FakeService  : private juce::Thread
    {
    public:
        explicit FakeService (juce::StringArray answersToGive)  : Thread ("Fake service"), answers (std::move (answersToGive))
        {
            listener.createListener (0, "127.0.0.1");
            port = listener.getBoundPort();
            startThread();
        }

        ~FakeService() override
        {
            signalThreadShouldExit();
            listener.close();
            stopThread (5000);
        }

        juce::StringArray getRequests()
        {
            const juce::ScopedLock lock (mutex);
            return requests;
        }

        static juce::String answer (int status, const juce::String& body)
        {
            return "HTTP/1.1 " + juce::String (status) + " x\r\nContent-Type: application/json\r\n\r\n" + body;
        }

        int port = 0;

    private:
        void run() override
        {
            for (const auto& answer : answers)
            {
                const std::unique_ptr<juce::StreamingSocket> connection (listener.waitForNextConnection());

                if (connection == nullptr)
                    return;

                juce::String request;
                char buffer[4096];

                while (! threadShouldExit() && ! isComplete (request))
                {
                    if (connection->waitUntilReady (true, 50) <= 0)
                        continue;

                    const int numRead = connection->read (buffer, sizeof (buffer), false);

                    if (numRead <= 0)
                        return;

                    request << juce::String::fromUTF8 (buffer, numRead);
                }

                {
                    const juce::ScopedLock lock (mutex);
                    requests.add (request);
                }

                if (answer.isEmpty())    // never answers
                {
                    wait (-1);
                    return;
                }

                // In two parts, as a network may deliver it.
                const auto numBytes = static_cast<int> (answer.getNumBytesAsUTF8());
                connection->write (answer.toRawUTF8(), numBytes / 2);
                wait (20);
                connection->write (answer.toRawUTF8() + numBytes / 2, numBytes - numBytes / 2);
            }
        }

        static bool isComplete (const juce::String& request)
        {
            const int headerEnd = request.indexOf ("\r\n\r\n");
            return headerEnd >= 0 && static_cast<int> (request.substring (headerEnd + 4).getNumBytesAsUTF8())
                                       >= request.fromFirstOccurrenceOf ("Content-Length: ", false, false).getIntValue();
        }

        const juce::StringArray answers;
        juce::StreamingSocket listener;
        juce::CriticalSection mutex;
        juce::StringArray requests;
    };

    const juce::String healthy = FakeService::answer (200, R"({"schema": "ai-daw.health", "version": 1})");

    juce::var makeBeat()
    {
        BeatProject project;
        project.tempoBpm = 142.0;
        project.patterns = { { "Verse", {}, { 2, { { 0, 960, 30, 100 } } } }, { "Hook", {}, {} } };
        project.patterns[1].drums.setStep (0, 0, { true, 110, 12 });
        project.playlist = { { 0, 0, 0 }, { 1, 0, 2 } };

        auto beat = juce::JSON::parse (ProjectSerializer::toJson (project, {}));
        auto* object = beat.getDynamicObject();
        object->setProperty ("schema", "ai-daw.beat");
        object->setProperty ("version", 1);
        object->setProperty ("name", "Dark Drill");
        object->setProperty ("key", juce::JSON::parse (R"({"root": "F#", "mode": "minor"})"));
        object->removeProperty ("channels");
        return beat;
    }

    juce::var makeAnalysis()
    {
        DrumPattern groove;
        groove.setStep (1, 4, { true, 99, 0 });
        const auto analysis = juce::JSON::parse (R"({"schema": "ai-daw.analysis", "version": 1, "tempo_bpm": 92.5, "tempo_steadiness": 0.9,
            "keys": [{"key": {"root": "F#", "mode": "minor"}, "confidence": 0.7}, {"key": {"root": "A", "mode": "major"}, "confidence": 0.2}],
            "chords": [{"name": "F#m"}, {"name": "D"}, {"name": "F#m"}, {"name": "D"}, {"name": "E"}]})");
        analysis.getDynamicObject()->setProperty ("groove", juce::JSON::parse (PatternSerializer::toJson (groove)));
        return analysis;
    }

    struct Outcome
    {
        juce::Result result { juce::Result::ok() };
        GeneratedBeat beat;
        bool wasCalled = false;
    };

    Outcome request (CoProducerClient& client, const juce::String& prompt = "drill")
    {
        Outcome outcome;
        client.requestBeat (prompt, "model", [&] (const juce::Result& result, const GeneratedBeat& beat) { outcome = { result, beat, true }; });

        for (int i = 0; i < 1000 && client.isBusy(); ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);

        return outcome;
    }

    CoProducerClient::Options optionsFor (int port)    { return { port, {}, 5000 }; }
}

class CoProducerTests  : public juce::UnitTest
{
public:
    CoProducerTests()  : juce::UnitTest ("Co-producer", "AIDrivenDAW") {}

    void runTest() override
    {
        beginTest ("A beat is read, and an invalid one changes nothing");
        {
            GeneratedBeat beat;
            const auto fromModel = makeBeat();
            fromModel.getDynamicObject()->setProperty ("engine", "model");
            expect (CoProducerClient::readBeat (fromModel, beat).wasOk() && beat.hasModelDrums);
            expect (CoProducerClient::readBeat (makeBeat(), beat).wasOk() && ! beat.hasModelDrums);
            expect (beat.name == "Dark Drill" && beat.key == "F# minor");
            expectEquals (beat.tempoBpm, 142.0);
            expectEquals (static_cast<int> (beat.patterns.size()), 2);
            expectEquals (beat.patterns[1].drums.getStep (0, 0).velocity, 110);
            expectEquals (static_cast<int> (beat.playlist.size()), 2);

            const std::pair<const char*, juce::var> mistakes[]
            {
                { "schema", "ai-daw.project" }, { "version", 2 }, { "tempo_bpm", 1000 }, { "patterns", juce::Array<juce::var>() },
                { "playlist", juce::JSON::parse (R"([{"pattern": 7, "track": 0, "start_bar": 0}])") }
            };

            for (const auto& [property, value] : mistakes)
            {
                const auto wrong = makeBeat();
                wrong.getDynamicObject()->setProperty (property, value);
                expect (CoProducerClient::readBeat (wrong, beat).failed(), property);
                expect (beat.name == "Dark Drill" && beat.patterns.size() == 2);
            }

            expect (CoProducerClient::readBeat ({}, beat).failed());
        }

        beginTest ("A beat replaces the patterns, or is added after the song");
        {
            GeneratedBeat beat;
            const auto fromModel = makeBeat();
            fromModel.getDynamicObject()->setProperty ("engine", "model");
            expect (CoProducerClient::readBeat (fromModel, beat).wasOk() && beat.hasModelDrums);
            expect (CoProducerClient::readBeat (makeBeat(), beat).wasOk() && ! beat.hasModelDrums);

            BeatProject project;
            project.channels[0].volumeDb = -7.0;
            project.patterns[0].melody.bars = 2;
            project.playlist = { { 0, 0, 1 } };    // until the end of bar 3

            auto added = project;
            expect (beat.addTo (added).wasOk());
            expectEquals (static_cast<int> (added.patterns.size()), 3);
            expect (added.playlist == std::vector<PlaylistClip> { { 0, 0, 1 }, { 1, 0, 3 }, { 2, 0, 5 } });
            expectEquals (added.tempoBpm, project.tempoBpm);

            auto replaced = project;
            beat.replaceIn (replaced);
            expect (replaced.playlist == beat.playlist && replaced.patterns.size() == 2);
            expectEquals (replaced.tempoBpm, 142.0);
            expectEquals (replaced.channels[0].volumeDb, -7.0);

            project.playlist = { { 0, 0, PlaylistClip::maxBars - 2 } };
            expect (beat.addTo (project).failed());
            project.playlist.clear();
            project.patterns.resize (BeatProject::maxPatterns - 1);
            expect (beat.addTo (project).failed());
            expectEquals (static_cast<int> (project.patterns.size()), BeatProject::maxPatterns - 1);
        }

        beginTest ("The client asks the service, and reads its beat");
        {
            FakeService service ({ healthy, FakeService::answer (200, juce::JSON::toString (makeBeat())) });
            CoProducerClient client (optionsFor (service.port));
            const auto prompt = juce::String::fromUTF8 ("dark \"drill\" caf\xc3\xa9");
            const auto outcome = request (client, prompt);
            expect (outcome.wasCalled && outcome.result.wasOk(), outcome.result.getErrorMessage());
            expect (outcome.beat.name == "Dark Drill" && ! outcome.beat.hasModelDrums);

            const auto sent = service.getRequests()[1];
            expect (sent.startsWith ("POST /v1/beats HTTP/1.1\r\n") && sent.contains ("X-AI-DAW: 1\r\n"));
            const auto body = juce::JSON::parse (sent.fromFirstOccurrenceOf ("\r\n\r\n", false, false));
            expect (body["schema"] == juce::var ("ai-daw.beat-request") && body["prompt"] == juce::var (prompt) && body["engine"] == juce::var ("model"));
        }

        beginTest ("A reference track is analyzed");
        {
            FakeService service ({ healthy, FakeService::answer (200, juce::JSON::toString (makeAnalysis())) });
            CoProducerClient client (optionsFor (service.port));
            const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("song.mp3");
            ReferenceAnalysis analysis;
            client.requestAnalysis (file, [&] (const juce::Result& result, const ReferenceAnalysis& found)
            {
                expect (result.wasOk(), result.getErrorMessage());
                analysis = found;
            });

            for (int i = 0; i < 500 && client.isBusy(); ++i)
                juce::MessageManager::getInstance()->runDispatchLoopUntil (10);

            const auto sent = service.getRequests()[1];
            expect (sent.startsWith ("POST /v1/analyses "));
            expect (juce::JSON::parse (sent.fromFirstOccurrenceOf ("\r\n\r\n", false, false))["path"] == juce::var (file.getFullPathName()));
            expectEquals (analysis.toDescription(), juce::String ("92.5 BPM, F# minor, chords F#m D"));
            expect (analysis.isTempoSteady && analysis.keys[1] == "A major");
            expectEquals (analysis.groove.getStep (1, 4).velocity, 99);

            for (const auto* property : { "schema", "tempo_bpm", "keys", "chords", "groove" })
            {
                const auto wrong = makeAnalysis();
                wrong.getDynamicObject()->removeProperty (property);
                expect (CoProducerClient::readAnalysis (wrong, analysis).failed(), property);
            }

            expectEquals (analysis.tempoBpm, 92.5);
        }

        beginTest ("Problems are explained");
        {
            {
                FakeService service ({ healthy, FakeService::answer (422, R"({"schema": "ai-daw.error", "message": "Sign in first."})") });
                CoProducerClient client (optionsFor (service.port));
                expectEquals (request (client).result.getErrorMessage(), juce::String ("Sign in first."));
            }
            {
                FakeService service ({ healthy, FakeService::answer (200, juce::JSON::toString (makeBeat()).dropLastCharacters (20)) });
                CoProducerClient client (optionsFor (service.port));
                expect (request (client).result.getErrorMessage().contains ("cut short"));
            }
            {
                FakeService service ({ healthy, juce::String() });
                CoProducerClient client ({ service.port, {}, 200 });
                expect (request (client).result.getErrorMessage().contains ("too long"));
            }

            int unusedPort = 0;
            {
                juce::StreamingSocket socket;
                socket.createListener (0, "127.0.0.1");
                unusedPort = socket.getBoundPort();
            }

            CoProducerClient notSetUp (optionsFor (unusedPort));
            expect (request (notSetUp).result.getErrorMessage().contains ("setup.bat"));

            CoProducerClient cannotStart ({ unusedPort, { "/no/such/program" }, 5000 });
            expect (request (cannotStart).result.failed());
        }

        beginTest ("A cancelled request never answers");
        {
            FakeService service ({ healthy, juce::String() });
            CoProducerClient client (optionsFor (service.port));
            bool wasCalled = false;
            client.requestBeat ("drill", "builtin", [&] (const juce::Result&, const GeneratedBeat&) { wasCalled = true; });
            expect (client.isBusy());

            for (int i = 0; i < 500 && service.getRequests().size() < 2; ++i)
                juce::MessageManager::getInstance()->runDispatchLoopUntil (10);

            const auto start = juce::Time::getMillisecondCounter();
            client.cancel();
            expect (juce::Time::getMillisecondCounter() - start < 2000);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            expect (! client.isBusy() && ! wasCalled);
        }
    }
};

static CoProducerTests coProducerTests;
