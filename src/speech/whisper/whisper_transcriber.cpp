#include "speech/whisper/whisper_transcriber.hpp"

#include "core/log.hpp"
#include "speech/russian_letters.hpp"
#include "speech/text.hpp"

#include <ggml-backend.h>
#include <whisper.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <exception>
#include <format>
#include <limits>
#include <mutex>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace rtx::speech {

namespace {

using Clock = std::chrono::steady_clock;

constexpr int kBeams = 5;

[[nodiscard]] double secondsSince(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

// Only problems reach the log of the viewer; the library is very talkative otherwise.
void forwardLog(ggml_log_level level, const char* text, void* /*user*/) {
    const std::string_view message = trimmed(text != nullptr ? text : "");
    if (message.empty()) {
        return;
    }
    if (level == GGML_LOG_LEVEL_ERROR) {
        core::logError("[speech] {}", message);
    } else if (level == GGML_LOG_LEVEL_WARN) {
        core::logWarn("[speech] {}", message);
    }
}

// Names of the GPUs in the order that whisper_context_params::gpu_device counts them. The first
// call creates ggml's Vulkan instance.
[[nodiscard]] std::vector<std::string> gpuNames() {
    std::vector<std::string> names;
    for (std::size_t i = 0; i < ggml_backend_dev_count(); ++i) {
        ggml_backend_dev_t device = ggml_backend_dev_get(i);
        const auto type = ggml_backend_dev_type(device);
        if (type == GGML_BACKEND_DEVICE_TYPE_GPU || type == GGML_BACKEND_DEVICE_TYPE_IGPU) {
            names.emplace_back(ggml_backend_dev_description(device));
        }
    }
    return names;
}

[[nodiscard]] int threadCount() {
    // One thread per physical core; more slow the matrix code down.
    return static_cast<int>(std::max(1U, std::thread::hardware_concurrency() / 2));
}

struct ContextDeleter {
    void operator()(whisper_context* context) const noexcept { whisper_free(context); }
};
using Context = std::unique_ptr<whisper_context, ContextDeleter>;

// Keeps Russian letters out of the text while it is being recognised, so that the model takes its
// next best spelling. The language setting alone does not do that: the model still writes a Russian
// letter in a Ukrainian phrase now and then.
class RussianLetterFilter {
public:
    RussianLetterFilter() = default;
    explicit RussianLetterFilter(whisper_context* context) {
        for (whisper_token token = 0; token < whisper_token_eot(context); ++token) {
            const std::string_view text = whisper_token_to_str(context, token);
            if (hasRussianLetter(text)) {
                always_.push_back(token);
            } else if (hasRussianLetter(text, kLeadBytes[0])) {
                afterLead_[0].push_back(token);
            } else if (hasRussianLetter(text, kLeadBytes[1])) {
                afterLead_[1].push_back(token);
            }
        }
    }

    // For whisper_full_params::logits_filter_callback; runs on several threads at once.
    static void apply(whisper_context* context, whisper_state* /*state*/,
                      const whisper_token_data* tokens, int count, float* logits, void* user) {
        const auto& self = *static_cast<const RussianLetterFilter*>(user);
        forbid(self.always_, logits);
        if (count == 0 || tokens[count - 1].id >= whisper_token_eot(context)) {
            return;
        }
        const std::string_view last = whisper_token_to_str(context, tokens[count - 1].id);
        for (std::size_t i = 0; i < kLeadBytes.size(); ++i) {
            if (last.ends_with(kLeadBytes[i])) {
                forbid(self.afterLead_[i], logits);
            }
        }
    }

private:
    // The first bytes of all Russian letters in UTF-8.
    static constexpr std::array<char, 2> kLeadBytes = {'\xD0', '\xD1'};

    static void forbid(const std::vector<whisper_token>& tokens, float* logits) {
        for (const whisper_token token : tokens) {
            logits[token] = -std::numeric_limits<float>::infinity();
        }
    }

    std::vector<whisper_token> always_;
    std::array<std::vector<whisper_token>, 2> afterLead_;  // complete a letter after kLeadBytes[i]
};

class WhisperTranscriber final : public Transcriber {
public:
    WhisperTranscriber() : thread_([this](const std::stop_token& stop) { run(stop); }) {}
    WhisperTranscriber(const WhisperTranscriber&) = delete;
    WhisperTranscriber& operator=(const WhisperTranscriber&) = delete;
    WhisperTranscriber(WhisperTranscriber&&) = delete;
    WhisperTranscriber& operator=(WhisperTranscriber&&) = delete;
    ~WhisperTranscriber() override = default;  // the thread is the last member: it ends first

    void prepare(const Engine& engine) override { push(Prepare{.engine = engine}); }
    void transcribe(TranscriptionRequest request) override { push(std::move(request)); }
    void release() override { push(Release{}); }

    [[nodiscard]] std::optional<Event> takeEvent() override {
        const std::scoped_lock lock(mutex_);
        if (events_.empty()) {
            return std::nullopt;
        }
        Event event = std::move(events_.front());
        events_.pop_front();
        return event;
    }

private:
    struct Prepare {
        Engine engine;
    };
    struct Release {};
    using Job = std::variant<Prepare, TranscriptionRequest, Release>;

    void push(Job job) {
        {
            const std::scoped_lock lock(mutex_);
            jobs_.push_back(std::move(job));
        }
        wake_.notify_all();
    }

    void emit(Event event) {
        const std::scoped_lock lock(mutex_);
        events_.push_back(std::move(event));
    }

    void run(const std::stop_token& stop) {
        std::unique_lock lock(mutex_);
        while (wake_.wait(lock, stop, [this] { return !jobs_.empty(); })) {
            if (stop.stop_requested()) {
                break;
            }
            const Job job = std::move(jobs_.front());
            jobs_.pop_front();
            lock.unlock();
            if (const auto* prepare = std::get_if<Prepare>(&job)) {
                // load() reports its errors itself.
                [[maybe_unused]] const auto loaded = load(prepare->engine);
            } else if (const auto* request = std::get_if<TranscriptionRequest>(&job)) {
                if (auto transcript = recognise(*request, stop); transcript) {
                    emit(Finished{.transcript = std::move(*transcript)});
                } else {
                    emit(Failed{.error = transcript.error()});
                }
            } else {
                context_.reset();
            }
            lock.lock();
        }
        context_.reset();
    }

    [[nodiscard]] static Context createContext(const Engine& engine, std::optional<int> gpu) {
        whisper_context_params params = whisper_context_default_params();
        params.use_gpu = gpu.has_value();
        params.gpu_device = gpu.value_or(0);
        try {
            return Context{
                whisper_init_from_file_with_params(engine.modelFile.string().c_str(), params)};
        } catch (const std::exception& e) {
            core::logError("[speech] {}", e.what());
            return nullptr;
        }
    }

    [[nodiscard]] std::expected<void, core::Error> load(const Engine& engine) {
        if (context_ != nullptr && engine == engine_) {
            return {};
        }
        context_.reset();  // two models at once may not fit into the video memory
        emit(LoadStarted{});
        const auto start = Clock::now();
        whisper_log_set(&forwardLog, nullptr);
        ggml_log_set(&forwardLog, nullptr);

        Loaded loaded{.seconds = 0.0, .device = engine.device.name, .fallbackReason = {}};
        if (engine.device.kind == core::ComputeDevice::Kind::Gpu) {
            if (const auto gpu = core::matchGpu(engine.device, gpuNames()); gpu) {
                context_ = createContext(engine, static_cast<int>(*gpu));
                if (context_ == nullptr) {
                    loaded.fallbackReason =
                        std::format("the model could not be loaded on {}", engine.device.name);
                }
            } else {
                loaded.fallbackReason =
                    std::format("{} is not available for speech", engine.device.name);
            }
        }
        if (context_ == nullptr) {
            loaded.device = core::ComputeDevice{}.name;
            context_ = createContext(engine, std::nullopt);
        }
        if (context_ == nullptr) {
            core::Error error{.code = core::ErrorCode::Speech,
                              .message = std::format("The speech model {} could not be loaded; the "
                                                     "file may be damaged",
                                                     engine.modelFile.string())};
            emit(LoadFailed{.error = error});
            return std::unexpected(std::move(error));
        }
        filter_ = RussianLetterFilter{context_.get()};
        engine_ = engine;
        deviceInUse_ = loaded.device;
        loaded.seconds = secondsSince(start);
        emit(std::move(loaded));
        return {};
    }

    // The more likely of the two supported languages. The detection of the library itself chooses
    // among a hundred and may take Ukrainian for Russian.
    [[nodiscard]] const char* detectLanguage(const AudioClip& clip) {
        std::vector<float> probabilities(static_cast<std::size_t>(whisper_lang_max_id()) + 1);
        if (whisper_pcm_to_mel(context_.get(), clip.samples.data(),
                               static_cast<int>(clip.samples.size()), threadCount()) != 0 ||
            whisper_lang_auto_detect(context_.get(), 0, threadCount(), probabilities.data()) < 0) {
            return "uk";
        }
        const auto probability = [&](const char* code) {
            return probabilities[static_cast<std::size_t>(whisper_lang_id(code))];
        };
        return probability("en") > probability("uk") ? "en" : "uk";
    }

    [[nodiscard]] const char* languageCode(const TranscriptionRequest& request) {
        switch (request.language) {
        case Language::Ukrainian:
            return "uk";
        case Language::English:
            return "en";
        case Language::Auto:
            return detectLanguage(request.clip);
        }
        return "uk";
    }

    [[nodiscard]] std::expected<Transcript, core::Error>
    recognise(const TranscriptionRequest& request, const std::stop_token& stop) {
        if (auto loaded = load(request.engine); !loaded) {
            return std::unexpected(loaded.error());
        }
        whisper_full_params params = whisper_full_default_params(WHISPER_SAMPLING_BEAM_SEARCH);
        params.beam_search.beam_size = kBeams;
        params.n_threads = threadCount();
        params.no_timestamps = false;  // needed for phrases longer than one window
        params.print_progress = false;
        params.print_realtime = false;
        params.print_timestamps = false;
        params.print_special = false;
        if (!request.prompt.empty()) {
            params.initial_prompt = request.prompt.c_str();
            params.carry_initial_prompt = true;
        }
        params.logits_filter_callback = &RussianLetterFilter::apply;
        params.logits_filter_callback_user_data = &filter_;
        params.abort_callback = [](void* user) {
            return static_cast<const std::stop_token*>(user)->stop_requested();
        };
        params.abort_callback_user_data =
            const_cast<std::stop_token*>(&stop);  // NOLINT(cppcoreguidelines-pro-type-const-cast)

        Transcript transcript{.text = {},
                              .audioSeconds = request.clip.seconds(),
                              .recognitionSeconds = 0.0,
                              .model = request.engine.modelName,
                              .device = deviceInUse_,
                              .language = {},
                              .promptTokens = 0,
                              .promptLimit = (whisper_n_text_ctx(context_.get()) / 2) - 1};
        const auto start = Clock::now();
        try {
            if (!request.prompt.empty()) {
                // A token has at least one byte. whisper_token_count() would log an error.
                std::vector<whisper_token> tokens(request.prompt.size());
                transcript.promptTokens =
                    whisper_tokenize(context_.get(), request.prompt.c_str(), tokens.data(),
                                     static_cast<int>(tokens.size()));
            }
            params.language = languageCode(request);
            const int result = whisper_full(context_.get(), params, request.clip.samples.data(),
                                            static_cast<int>(request.clip.samples.size()));
            if (result != 0) {
                return core::makeError(core::ErrorCode::Speech,
                                       std::format("Speech recognition failed (code {})", result));
            }
        } catch (const std::exception& e) {
            context_.reset();  // its state is unknown now; the next phrase loads it again
            return core::makeError(core::ErrorCode::Speech,
                                   std::format("Speech recognition failed: {}", e.what()));
        }
        for (int i = 0; i < whisper_full_n_segments(context_.get()); ++i) {
            transcript.text += whisper_full_get_segment_text(context_.get(), i);
        }
        transcript.text = std::string{trimmed(transcript.text)};
        transcript.recognitionSeconds = secondsSince(start);
        if (const char* code = whisper_lang_str(whisper_full_lang_id(context_.get()));
            code != nullptr) {
            transcript.language = code;
        }
        return transcript;
    }

    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::deque<Job> jobs_;
    std::deque<Event> events_;

    // Used by the thread only.
    Context context_;
    RussianLetterFilter filter_;  // for the vocabulary of context_
    Engine engine_;
    std::string deviceInUse_;

    std::jthread thread_;
};

}  // namespace

std::unique_ptr<Transcriber> createWhisperTranscriber() {
    return std::make_unique<WhisperTranscriber>();
}

}  // namespace rtx::speech
