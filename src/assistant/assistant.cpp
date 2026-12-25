#include "assistant/assistant.hpp"

#include "assistant/commands.hpp"
#include "core/log.hpp"
#include "speech/audio_clip.hpp"
#include "speech/text.hpp"
#include "speech/vocabulary.hpp"

#include <format>
#include <utility>
#include <variant>

namespace rtx::assistant {

namespace {

// How often the model folder is checked for a file that was put there by hand.
constexpr std::chrono::seconds kScanInterval{2};

template <class... Fs>
struct Overloaded : Fs... {
    using Fs::operator()...;
};

}  // namespace

Assistant::Assistant(AssistantConfig config, std::unique_ptr<speech::VoiceRecorder> recorder,
                     std::unique_ptr<speech::Transcriber> transcriber)
    : config_(std::move(config)), models_(speech::listModels(config_.modelDirectory)),
      model_(speech::defaultModel(models_)), lastScan_(std::chrono::steady_clock::now()),
      transcriber_(std::move(transcriber)), recorder_(std::move(recorder)) {
    if (!config_.model.empty()) {
        if (const auto index = speech::findModel(models_, config_.model); index) {
            model_ = *index;
        } else {
            warn(std::format("There is no speech model '{}'", config_.model));
        }
    }
    (void)readPrompt();
}

void Assistant::inform(std::string text) {
    notice_ = {.text = std::move(text), .error = false};
}

void Assistant::warn(std::string text) {
    if (!notice_.error || notice_.text != text) {
        core::logWarn("{}", text);
    }
    notice_ = {.text = std::move(text), .error = true};
}

bool Assistant::send() {
    const std::string_view text = speech::trimmed(draft_.text);
    if (text.empty()) {
        return false;
    }
    if (!deliver(std::string{text}, draft_.phrases)) {
        return false;
    }
    draft_.text.clear();
    draft_.phrases.clear();
    return true;
}

bool Assistant::deliver(const std::string& message, std::vector<Phrase>& phrases) {
    if (sentenceHandler_ && !isCommand(message)) {
        if (auto problem = sentenceHandler_(message); problem) {
            warn(std::move(*problem));
            return false;
        }
        notice_ = {};
    }
    history_.emplace_back(Message{.text = message, .phrases = std::move(phrases)});
    if (commandHandler_ && isCommand(message)) {
        commandHandler_(message);
    }
    return true;
}

void Assistant::markUndone(std::uint64_t mark) {
    for (ChatEntry& entry : history_) {
        if (auto* reply = std::get_if<Reply>(&entry);
            reply != nullptr && reply->changes && reply->changes->mark == mark) {
            reply->changes->undone = true;
        }
    }
}

speech::Engine Assistant::engine() const {
    const speech::ModelInfo& model = models_[model_];
    return {.modelFile = config_.modelDirectory / model.fileName(),
            .modelName = model.name,
            .device = config_.devices[config_.device]};
}

std::string Assistant::readPrompt() {
    const auto vocabulary = speech::loadVocabulary(config_.vocabularyFile);
    if (!vocabulary) {
        termCount_ = 0;
        vocabularyProblem_ = vocabulary.error().message;
        return {};
    }
    if (vocabulary->terms.size() != termCount_) {
        vocabularyProblem_.clear();  // the next phrase tells whether the new list fits
    }
    termCount_ = vocabulary->terms.size();
    return vocabulary->prompt();
}

bool Assistant::canRecord() const {
    return models_[model_].installed;
}

void Assistant::startRecording() {
    notice_ = {};
    recording_ = true;
    recorder_->start();
    // Loading starts while the user speaks, which hides most of its time.
    transcriber_->prepare(engine());
}

void Assistant::stopRecording(bool sendAtOnce) {
    sendRecording_ = sendAtOnce;
    recorder_->stop();
    recording_ = false;
}

void Assistant::update(bool microphoneHeld, bool interrupted) {
    if (microphoneHeld && !held_ && !recording_ && canRecord()) {
        startRecording();
    } else if (!microphoneHeld && recording_) {
        stopRecording(sendSpeechAtOnce_ && !interrupted);
    } else if (recording_ && recorder_->status().seconds >= speech::kMaxClipSeconds) {
        stopRecording(false);  // the user has not finished: the text can be continued
        inform("The recording reached its limit of 2 minutes");
    }
    held_ = microphoneHeld;

    pollRecorder();
    pollTranscriber();
    pollDownload();

    if (draft_.text.empty()) {
        draft_.phrases.clear();
    }
    if (!canRecord() && std::chrono::steady_clock::now() - lastScan_ > kScanInterval) {
        refreshModels();
    }
}

void Assistant::pollRecorder() {
    while (auto result = recorder_->takeResult()) {
        if (recorder_->status().state == speech::VoiceRecorder::State::Idle) {
            recording_ = false;  // also when the microphone disappeared while the button is held
        }
        const bool sendAtOnce = std::exchange(sendRecording_, false);
        if (!*result) {
            warn(result->error().message);
            continue;
        }
        submitClip(std::move(**result), sendAtOnce);
    }
}

void Assistant::submitClip(speech::AudioClip clip, bool sendAtOnce) {
    switch (speech::judgeClip(clip)) {
    case speech::ClipVerdict::TooShort:
        inform("Too short: hold the button while you speak");
        return;
    case speech::ClipVerdict::Silent:
        inform(std::format("No speech was heard ({})", recorder_->status().microphone));
        return;
    case speech::ClipVerdict::Usable:
        break;
    }
    ++queued_;
    sendQueued_.push_back(sendAtOnce);
    transcriber_->transcribe({.clip = std::move(clip),
                              .engine = engine(),
                              .language = config_.language,
                              .prompt = readPrompt()});
}

void Assistant::pollTranscriber() {
    using T = speech::Transcriber;
    while (auto event = transcriber_->takeEvent()) {
        std::visit(Overloaded{
                       [&](const T::LoadStarted&) { loading_ = true; },
                       [&](const T::Loaded& loaded) {
                           loading_ = false;
                           core::logInfo("Speech model loaded on {} in {:.2f} s", loaded.device,
                                         loaded.seconds);
                           fallbackReason_ = loaded.fallbackReason;
                           if (!fallbackReason_.empty()) {
                               warn(std::format("Speech runs on the CPU: {}", fallbackReason_));
                           }
                       },
                       [&](const T::LoadFailed& failed) {
                           loading_ = false;
                           warn(failed.error.message);
                       },
                       [&](T::Finished& done) { finished(std::move(done.transcript)); },
                       [&](const T::Failed& failed) {
                           --queued_;
                           sendQueued_.pop_front();
                           warn(failed.error.message);
                       },
                   },
                   *event);
    }
}

void Assistant::finished(speech::Transcript transcript) {
    --queued_;
    const bool sendAtOnce = sendQueued_.front();
    sendQueued_.pop_front();
    if (transcript.promptTokens > transcript.promptLimit) {
        vocabularyProblem_ =
            std::format("The vocabulary is too long ({} of {} tokens): its first terms are ignored",
                        transcript.promptTokens, transcript.promptLimit);
    } else if (transcript.promptTokens > 0) {
        vocabularyProblem_.clear();
    }
    Phrase phrase{.audioSeconds = transcript.audioSeconds,
                  .recognitionSeconds = transcript.recognitionSeconds,
                  .model = std::move(transcript.model),
                  .device = std::move(transcript.device),
                  .language = std::move(transcript.language)};
    if (config_.logTranscripts) {
        core::logInfo("voice: {} | prompt {} tokens | {}", describe(phrase),
                      transcript.promptTokens, transcript.text);
    }
    if (transcript.text.empty()) {
        inform("No speech was recognised");
        return;
    }
    std::string summary = describe(phrase);
    if (!fallbackReason_.empty()) {
        summary += std::format(" ({})", fallbackReason_);
    }
    inform(std::move(summary));
    if (sendAtOnce) {
        std::vector<Phrase> phrases{phrase};
        if (deliver(transcript.text, phrases)) {
            return;
        }
        // The notice says why; the text waits in the input field.
    }
    draft_.pending.push_back({.text = std::move(transcript.text), .phrase = std::move(phrase)});
}

void Assistant::refreshModels() {
    const std::string selected = models_[model_].name;
    models_ = speech::listModels(config_.modelDirectory);
    model_ = speech::findModel(models_, selected).value_or(speech::defaultModel(models_));
    lastScan_ = std::chrono::steady_clock::now();
}

void Assistant::selectModel(std::size_t index) {
    if (busy() || index >= models_.size() || index == model_) {
        return;
    }
    model_ = index;
    transcriber_->release();
}

void Assistant::selectDevice(std::size_t index) {
    if (busy() || index >= config_.devices.size() || index == config_.device) {
        return;
    }
    config_.device = index;
    transcriber_->release();
}

void Assistant::selectLanguage(speech::Language language) {
    if (!busy()) {
        config_.language = language;
    }
}

void Assistant::startDownload() {
    if (models_[model_].downloadable && !models_[model_].installed) {
        notice_ = {};
        download_.start(speech::remoteFile(models_[model_], config_.modelDirectory));
    }
}

void Assistant::pollDownload() {
    if (!download_.busy()) {
        return;
    }
    download_.poll();
    if (download_.state() == core::FileDownload::State::Finished) {
        refreshModels();
        inform(std::format("The model {} is ready", download_.name()));
    }
}

}  // namespace rtx::assistant
