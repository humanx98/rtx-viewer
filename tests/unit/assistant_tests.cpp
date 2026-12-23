#include "assistant/assistant.hpp"

#include <catch2/catch_test_macros.hpp>

#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace rtx::assistant;
using namespace rtx::speech;
using rtx::core::ComputeDevice;
using rtx::core::GpuDescription;
using rtx::core::makeComputeDevices;

namespace {

class FakeRecorder final : public VoiceRecorder {
public:
    void start() override {
        ++starts;
        current.state = State::Recording;
    }
    void stop() override {
        ++stops;
        current.state = State::Idle;
    }
    [[nodiscard]] Status status() const override { return current; }
    [[nodiscard]] std::optional<std::expected<AudioClip, rtx::core::Error>> takeResult() override {
        if (results.empty()) {
            return std::nullopt;
        }
        auto result = std::move(results.front());
        results.pop_front();
        return result;
    }

    int starts{0};
    int stops{0};
    Status current;
    std::deque<std::expected<AudioClip, rtx::core::Error>> results;
};

class FakeTranscriber final : public Transcriber {
public:
    void prepare(const Engine& engine) override { prepared.push_back(engine); }
    void transcribe(TranscriptionRequest request) override {
        requests.push_back(std::move(request));
    }
    void release() override { ++releases; }
    [[nodiscard]] std::optional<Event> takeEvent() override {
        if (events.empty()) {
            return std::nullopt;
        }
        Event event = std::move(events.front());
        events.pop_front();
        return event;
    }

    void answer(const std::string& text) {
        Transcript transcript;
        transcript.text = text;
        transcript.audioSeconds = 2.0;
        transcript.recognitionSeconds = 0.5;
        events.emplace_back(Finished{.transcript = transcript});
    }

    std::vector<Engine> prepared;
    std::vector<TranscriptionRequest> requests;
    int releases{0};
    std::deque<Event> events;
};

AudioClip speechClip(double seconds = 1.0) {
    return {.samples = std::vector<float>(static_cast<std::size_t>(seconds * kSampleRate), 0.2F)};
}

// An assistant with one installed model ("test") and fakes for the hardware.
struct Fixture {
    // The name is random because CTest may run several tests at the same time.
    Fixture()
        : directory(std::filesystem::temp_directory_path() /
                    ("rtx-viewer-assistant-tests-" + std::to_string(std::random_device{}()))) {
        std::filesystem::create_directories(directory);
        std::ofstream(directory / "ggml-test.bin") << "x";
        std::ofstream(directory / "ggml-test2.bin") << "x";
        std::ofstream(directory / "terms.txt") << "HIPRT\nVulkan\n";
        auto ownedRecorder = std::make_unique<FakeRecorder>();
        auto ownedTranscriber = std::make_unique<FakeTranscriber>();
        recorder = ownedRecorder.get();
        transcriber = ownedTranscriber.get();
        const std::vector<GpuDescription> gpus{
            {.name = "Big", .discrete = true, .integrated = false}};
        assistant =
            std::make_unique<Assistant>(AssistantConfig{.modelDirectory = directory,
                                                        .vocabularyFile = directory / "terms.txt",
                                                        .devices = makeComputeDevices(gpus),
                                                        .device = 0,
                                                        .language = Language::Ukrainian,
                                                        .model = "test",
                                                        .logTranscripts = false},
                                        std::move(ownedRecorder), std::move(ownedTranscriber));
    }
    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;
    Fixture(Fixture&&) = delete;
    Fixture& operator=(Fixture&&) = delete;
    ~Fixture() {
        std::error_code ec;
        std::filesystem::remove_all(directory, ec);
    }

    // Holds and releases the button and delivers `clip`.
    void dictate(AudioClip clip) const {
        assistant->update(true);
        assistant->update(false);
        recorder->results.emplace_back(std::move(clip));
        assistant->update(false);
    }

    std::filesystem::path directory;
    FakeRecorder* recorder{nullptr};
    FakeTranscriber* transcriber{nullptr};
    std::unique_ptr<Assistant> assistant;
};

}  // namespace

TEST_CASE("a transcript continues the text with one space", "[assistant]") {
    CHECK(continuation("", "Привіт") == "Привіт");
    CHECK(continuation("Привіт,", "світе") == " світе");
    CHECK(continuation("Привіт ", "світе") == "світе");
    CHECK(continuation("Привіт\n", "світе") == "світе");
    CHECK(continuation("Привіт", "").empty());
}

TEST_CASE("sending moves the trimmed draft to the history", "[assistant]") {
    const Fixture f;
    CHECK_FALSE(f.assistant->send());
    f.assistant->draft().text = "  \n ";
    CHECK_FALSE(f.assistant->send());
    CHECK(f.assistant->history().empty());
    f.assistant->draft().text = " Ґанок, її об’єкт \n";
    CHECK(f.assistant->send());
    REQUIRE(f.assistant->history().size() == 1);
    CHECK(std::get<Message>(f.assistant->history()[0]).text == "Ґанок, її об’єкт");
    CHECK(std::get<Message>(f.assistant->history()[0]).phrases.empty());
    CHECK(f.assistant->draft().text.empty());
}

TEST_CASE("Speech is sent at once only when it is wanted", "[assistant]") {
    const Fixture f;
    std::vector<std::string> sentences;
    std::optional<std::string> refusal;
    f.assistant->onSentence([&](std::string_view text) {
        if (!refusal) {
            sentences.emplace_back(text);
        }
        return refusal;
    });
    CHECK_FALSE(f.assistant->sendsSpeechAtOnce());
    f.assistant->sendSpeechAtOnce(true);
    f.assistant->draft().text = "written";
    f.dictate(speechClip());
    f.assistant->sendSpeechAtOnce(false);  // too late for this recording
    f.transcriber->answer("spoken");
    f.assistant->update(false);
    CHECK(sentences == std::vector<std::string>{"spoken"});
    CHECK(f.assistant->draft().text == "written");
    CHECK(f.assistant->draft().pending.empty());
    REQUIRE(f.assistant->history().size() == 1);
    CHECK(std::get<Message>(f.assistant->history()[0]).phrases.size() == 1);

    // Not wanted: it waits in the input field.
    f.dictate(speechClip());
    f.transcriber->answer("second");
    f.assistant->update(false);
    CHECK(sentences.size() == 1);
    REQUIRE(f.assistant->draft().pending.size() == 1);

    // Nobody can take it now: it is not lost.
    f.assistant->sendSpeechAtOnce(true);
    refusal = "busy";
    f.dictate(speechClip());
    f.transcriber->answer("third");
    f.assistant->update(false);
    CHECK(f.assistant->notice().error);
    REQUIRE(f.assistant->draft().pending.size() == 2);
    CHECK(f.assistant->draft().pending[1].text == "third");

    // Another window came to the front: the user has not finished.
    refusal.reset();
    f.assistant->update(true);
    f.assistant->update(false, true);
    f.recorder->results.emplace_back(speechClip());
    f.assistant->update(false);
    f.transcriber->answer("fourth");
    f.assistant->update(false);
    CHECK(sentences.size() == 1);
    CHECK(f.assistant->draft().pending.size() == 3);
}

TEST_CASE("Only messages that start with a slash are commands", "[assistant]") {
    Fixture f;
    std::vector<std::string> received;
    f.assistant->onCommand([&](std::string_view text) {
        received.emplace_back(text);
        f.assistant->addReply({.blocks = {"done"}});
    });
    for (const char* text : {"hello", "  /list  ", "a/b"}) {
        f.assistant->draft().text = text;
        CHECK(f.assistant->send());
    }
    CHECK(received == std::vector<std::string>{"/list"});
    // The answer is below its command; a plain message has none.
    REQUIRE(f.assistant->history().size() == 4);
    CHECK(std::get<Message>(f.assistant->history()[1]).text == "/list");
    CHECK(std::holds_alternative<Reply>(f.assistant->history()[2]));
}

TEST_CASE("recording runs only while the button is held", "[assistant]") {
    const Fixture f;
    f.assistant->update(false);
    CHECK(f.recorder->starts == 0);
    CHECK(f.transcriber->prepared.empty());  // no model before the first use
    f.assistant->update(true);
    f.assistant->update(true);
    CHECK(f.assistant->recording());
    CHECK(f.recorder->starts == 1);
    REQUIRE(f.transcriber->prepared.size() == 1);
    CHECK(f.transcriber->prepared[0].modelName == "test");
    CHECK(f.transcriber->prepared[0].device.name == "Big");
    CHECK(f.recorder->stops == 0);
    f.assistant->update(false);
    CHECK_FALSE(f.assistant->recording());
    CHECK(f.recorder->stops == 1);
}

TEST_CASE("transcripts are added to the draft and never sent", "[assistant]") {
    const Fixture f;
    f.assistant->draft().text = "Перше.";
    f.dictate(speechClip());
    REQUIRE(f.transcriber->requests.size() == 1);
    CHECK(f.transcriber->requests[0].prompt == "HIPRT, Vulkan.");
    CHECK(f.transcriber->requests[0].language == Language::Ukrainian);
    CHECK(f.assistant->recognising() == 1);

    f.dictate(speechClip());  // a second phrase while the first is recognised
    CHECK(f.assistant->recognising() == 2);
    f.transcriber->answer("Друге.");
    f.transcriber->answer("Третє.");
    f.assistant->update(false);
    CHECK(f.assistant->recognising() == 0);
    CHECK(f.assistant->draft().text == "Перше.");  // the panel adds them
    CHECK(applyPending(f.assistant->draft()));
    CHECK_FALSE(applyPending(f.assistant->draft()));
    CHECK(f.assistant->draft().text == "Перше. Друге. Третє.");
    CHECK(f.assistant->history().empty());

    CHECK(f.assistant->send());
    REQUIRE(std::get<Message>(f.assistant->history()[0]).phrases.size() == 2);
    CHECK(std::get<Message>(f.assistant->history()[0]).phrases[0].recognitionSeconds == 0.5);
}

TEST_CASE("a phrase that arrives after sending belongs to the next message", "[assistant]") {
    const Fixture f;
    f.dictate(speechClip());
    f.assistant->draft().text = "typed";
    f.transcriber->answer("spoken");
    f.assistant->update(false);
    CHECK(f.assistant->send());  // the user has not seen the transcript yet
    CHECK(std::get<Message>(f.assistant->history()[0]).text == "typed");
    CHECK(std::get<Message>(f.assistant->history()[0]).phrases.empty());
    applyPending(f.assistant->draft());
    CHECK(f.assistant->draft().text == "spoken");
    CHECK(f.assistant->draft().phrases.size() == 1);
    f.assistant->draft().text.clear();  // deleted by the user
    f.assistant->update(false);
    CHECK(f.assistant->draft().phrases.empty());
}

TEST_CASE("short and silent recordings only give a hint", "[assistant]") {
    const Fixture f;
    f.dictate(speechClip(0.1));
    CHECK_FALSE(f.assistant->notice().text.empty());
    CHECK_FALSE(f.assistant->notice().error);
    f.dictate({.samples = std::vector<float>(kSampleRate, 0.0F)});
    CHECK_FALSE(f.assistant->notice().text.empty());
    CHECK(f.transcriber->requests.empty());
    CHECK_FALSE(f.assistant->busy());
}

TEST_CASE("the recording ends at the length limit", "[assistant]") {
    const Fixture f;
    f.assistant->update(true);
    f.recorder->current.seconds = kMaxClipSeconds;
    f.assistant->update(true);
    CHECK(f.recorder->stops == 1);
    f.recorder->current.seconds = 0.0;
    f.assistant->update(true);  // still held: no new recording
    CHECK(f.recorder->starts == 1);
    f.assistant->update(false);
    f.assistant->update(true);
    CHECK(f.recorder->starts == 2);
}

TEST_CASE("microphone and recognition errors are shown", "[assistant]") {
    const Fixture f;
    f.assistant->update(true);
    f.recorder->current.state = VoiceRecorder::State::Idle;
    f.recorder->results.emplace_back(
        rtx::core::makeError(rtx::core::ErrorCode::Audio, "no microphone"));
    f.assistant->update(true);
    CHECK_FALSE(f.assistant->recording());
    CHECK(f.assistant->notice().error);
    CHECK(f.assistant->notice().text == "no microphone");
    f.assistant->update(false);

    f.dictate(speechClip());
    f.transcriber->events.emplace_back(
        Transcriber::Failed{.error = {rtx::core::ErrorCode::Speech, "broken"}});
    f.assistant->update(false);
    CHECK(f.assistant->notice().text == "broken");
    CHECK_FALSE(f.assistant->busy());
}

TEST_CASE("settings change only while voice input is idle", "[assistant]") {
    const Fixture f;
    const std::size_t other = *findModel(f.assistant->models(), "test2");
    f.assistant->update(true);
    f.assistant->selectDevice(1);
    f.assistant->selectModel(other);
    f.assistant->selectLanguage(Language::English);
    CHECK(f.assistant->device() == 0);
    CHECK(f.assistant->language() == Language::Ukrainian);
    CHECK(f.transcriber->releases == 0);
    f.assistant->update(false);

    f.assistant->selectDevice(1);
    f.assistant->selectDevice(1);
    f.assistant->selectModel(other);
    f.assistant->selectLanguage(Language::English);
    CHECK(f.transcriber->releases == 2);
    f.dictate(speechClip());
    REQUIRE(f.transcriber->requests.size() == 1);
    CHECK(f.transcriber->requests[0].engine.modelName == "test2");
    CHECK(f.transcriber->requests[0].engine.device.kind == ComputeDevice::Kind::Cpu);
    CHECK(f.transcriber->requests[0].language == Language::English);
}

TEST_CASE("without an installed model only the chat works", "[assistant]") {
    const Fixture f;
    f.assistant->selectModel(0);  // a known model that is not in the folder
    CHECK_FALSE(f.assistant->canRecord());
    f.assistant->update(true);
    CHECK(f.recorder->starts == 0);
    f.assistant->update(false);
    f.assistant->draft().text = "hello";
    CHECK(f.assistant->send());
}

TEST_CASE("a fallback and a long vocabulary are reported", "[assistant]") {
    const Fixture f;
    CHECK(f.assistant->termCount() == 2);
    f.dictate(speechClip());
    f.transcriber->events.emplace_back(Transcriber::LoadStarted{});
    f.assistant->update(false);
    CHECK(f.assistant->loadingModel());
    f.transcriber->events.emplace_back(
        Transcriber::Loaded{.seconds = 1.0, .device = "CPU", .fallbackReason = "no memory"});
    f.assistant->update(false);
    CHECK_FALSE(f.assistant->loadingModel());
    CHECK(f.assistant->notice().text.find("no memory") != std::string::npos);

    Transcript transcript;
    transcript.text = "text";
    transcript.promptTokens = 300;
    transcript.promptLimit = 223;
    f.transcriber->events.emplace_back(Transcriber::Finished{.transcript = transcript});
    f.assistant->update(false);
    CHECK(f.assistant->vocabularyProblem().find("300") != std::string::npos);
    CHECK(f.assistant->notice().text.find("no memory") != std::string::npos);
}

TEST_CASE("changes of the vocabulary file count for the next phrase", "[assistant]") {
    const Fixture f;
    std::ofstream(f.directory / "terms.txt") << "swapchain\n";
    f.dictate(speechClip());
    REQUIRE(f.transcriber->requests.size() == 1);
    CHECK(f.transcriber->requests[0].prompt == "swapchain.");
    CHECK(f.assistant->termCount() == 1);
    std::filesystem::remove(f.directory / "terms.txt");
    f.dictate(speechClip());
    CHECK(f.transcriber->requests[1].prompt.empty());
    CHECK_FALSE(f.assistant->vocabularyProblem().empty());
}
