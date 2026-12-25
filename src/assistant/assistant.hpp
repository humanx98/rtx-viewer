#pragma once

#include "assistant/draft.hpp"
#include "assistant/reply.hpp"
#include "core/compute_device.hpp"
#include "core/file_download.hpp"
#include "speech/speech_model.hpp"
#include "speech/transcriber.hpp"
#include "speech/voice_recorder.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace rtx::assistant {

struct Message {
    std::string text;
    std::vector<Phrase> phrases;  // empty for a typed message
};

// The chat: messages of the user and answers of the viewer.
using ChatEntry = std::variant<Message, Reply>;

struct AssistantConfig {
    std::filesystem::path modelDirectory;
    std::filesystem::path vocabularyFile;
    std::vector<core::ComputeDevice> devices;  // the default one first; not empty
    std::size_t device{0};
    speech::Language language{speech::Language::Ukrainian};
    std::string model;           // name of the model to start with; empty: the default
    bool logTranscripts{false};  // scripted checks
};

// A line under the chat: what happened last. Errors stay visible in another colour.
struct Notice {
    std::string text;
    bool error{false};
};

// Everything behind the Assistant panel: draft, history, voice input and the speech model. It runs
// on the UI thread and never waits; recording and recognition are behind interfaces.
class Assistant {
public:
    Assistant(AssistantConfig config, std::unique_ptr<speech::VoiceRecorder> recorder,
              std::unique_ptr<speech::Transcriber> transcriber);

    // Call once per frame. `microphoneHeld`: the record button is held down. `interrupted`: it is
    // not, but the user has not released it; the speech is then not sent at once.
    void update(bool microphoneHeld, bool interrupted = false);

    // --- Chat ---
    [[nodiscard]] Draft& draft() noexcept { return draft_; }
    // Moves the text of the draft to the history. Returns false when it is empty, or when it is a
    // sentence that cannot be taken now: it then stays in the draft with a notice.
    bool send();
    // Speech is sent as a message of its own when the record button is released. The text in the
    // input field stays there.
    [[nodiscard]] bool sendsSpeechAtOnce() const noexcept { return sendSpeechAtOnce_; }
    void sendSpeechAtOnce(bool wanted) noexcept { sendSpeechAtOnce_ = wanted; }
    [[nodiscard]] std::span<const ChatEntry> history() const noexcept { return history_; }
    // Receives every sent message that starts with `/` (after it is in the history).
    using CommandHandler = std::function<void(std::string_view)>;
    void onCommand(CommandHandler handler) { commandHandler_ = std::move(handler); }
    // Receives every other message, before it is in the history. Answers later, or returns why the
    // message cannot be taken.
    using SentenceHandler = std::function<std::optional<std::string>(std::string_view)>;
    void onSentence(SentenceHandler handler) { sentenceHandler_ = std::move(handler); }
    void addReply(Reply reply) { history_.emplace_back(std::move(reply)); }
    // The changes with this mark were taken back with the button of their reply.
    void markUndone(std::uint64_t mark);

    // --- Voice input ---
    [[nodiscard]] bool canRecord() const;
    [[nodiscard]] bool recording() const noexcept { return recording_; }
    [[nodiscard]] speech::VoiceRecorder::Status recorderStatus() const {
        return recorder_->status();
    }
    [[nodiscard]] bool loadingModel() const noexcept { return loading_; }
    [[nodiscard]] std::size_t recognising() const noexcept { return queued_; }
    // Recognises a clip as if it had just been recorded. `sendAtOnce`: see sendSpeechAtOnce().
    void submitClip(speech::AudioClip clip, bool sendAtOnce = false);
    [[nodiscard]] const Notice& notice() const noexcept { return notice_; }

    // --- Settings; changes are ignored while voice input is busy ---
    [[nodiscard]] bool busy() const noexcept { return recording_ || loading_ || queued_ > 0; }
    [[nodiscard]] std::span<const speech::ModelInfo> models() const noexcept { return models_; }
    [[nodiscard]] std::size_t model() const noexcept { return model_; }
    void selectModel(std::size_t index);
    // Looks at the model folder again.
    void refreshModels();
    [[nodiscard]] std::span<const core::ComputeDevice> devices() const noexcept {
        return config_.devices;
    }
    [[nodiscard]] std::size_t device() const noexcept { return config_.device; }
    void selectDevice(std::size_t index);
    [[nodiscard]] speech::Language language() const noexcept { return config_.language; }
    void selectLanguage(speech::Language language);

    // --- Vocabulary, as of the last phrase or start ---
    [[nodiscard]] const std::filesystem::path& vocabularyFile() const noexcept {
        return config_.vocabularyFile;
    }
    [[nodiscard]] std::size_t termCount() const noexcept { return termCount_; }
    // Set when the vocabulary is unreadable or too long.
    [[nodiscard]] const std::string& vocabularyProblem() const noexcept {
        return vocabularyProblem_;
    }

    // --- Model download ---
    void startDownload();
    void cancelDownload() { download_.cancel(); }
    [[nodiscard]] const core::FileDownload& download() const noexcept { return download_; }

private:
    [[nodiscard]] speech::Engine engine() const;
    void startRecording();
    void stopRecording(bool sendAtOnce);
    // Hands a message over and adds it to the history. Returns false when it cannot be taken now.
    bool deliver(const std::string& message, std::vector<Phrase>& phrases);
    void pollRecorder();
    void pollTranscriber();
    void pollDownload();
    void finished(speech::Transcript transcript);
    [[nodiscard]] std::string readPrompt();
    void inform(std::string text);
    void warn(std::string text);

    AssistantConfig config_;
    std::vector<speech::ModelInfo> models_;
    std::size_t model_{0};
    std::chrono::steady_clock::time_point lastScan_;

    Draft draft_;
    std::vector<ChatEntry> history_;
    CommandHandler commandHandler_;
    SentenceHandler sentenceHandler_;
    Notice notice_;

    bool sendSpeechAtOnce_{false};
    bool sendRecording_{false};    // the recording that has just ended is sent at once
    std::deque<bool> sendQueued_;  // the same for every phrase in the transcriber
    bool held_{false};
    bool recording_{false};
    bool loading_{false};
    std::size_t queued_{0};  // phrases handed to the transcriber and not answered yet
    std::size_t termCount_{0};
    std::string vocabularyProblem_;
    std::string fallbackReason_;

    core::FileDownload download_;
    // Last: their threads end first.
    std::unique_ptr<speech::Transcriber> transcriber_;
    std::unique_ptr<speech::VoiceRecorder> recorder_;
};

}  // namespace rtx::assistant
