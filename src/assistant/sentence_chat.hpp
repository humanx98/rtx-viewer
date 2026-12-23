#pragma once

#include "assistant/reply.hpp"
#include "language/language_model.hpp"
#include "operations/scene_operations.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace rtx::assistant {

// Carries out ordinary sentences: asks the language model what is meant and runs the operations.
// One sentence at a time; runs on the UI thread and never waits.
class SentenceChat {
public:
    using Answer = std::function<void(Reply)>;
    enum class State : std::uint8_t {
        Idle,
        Waiting,  // for operations that were asked for before
        Loading,  // the model
        Thinking,
        Running,  // the operations
    };

    // `operations` must outlive this object, and both what `answer` uses.
    SentenceChat(operations::SceneOperations& operations,
                 std::unique_ptr<language::LanguageModel> model, Answer answer);

    // Why a sentence cannot be taken now; nothing: run() may be called.
    [[nodiscard]] std::optional<std::string> refusal(std::string_view sentence) const;
    // The answer comes later, never from this call.
    void run(std::string_view sentence, language::Engine engine);
    // Gives up before the operations start. Answers that nothing was changed.
    void stop();
    // Call once per frame.
    void update();

    [[nodiscard]] State state() const noexcept { return state_; }
    [[nodiscard]] bool busy() const noexcept { return state_ != State::Idle; }
    // Since the present state began.
    [[nodiscard]] double seconds() const;

    // The model in memory: where it runs, or empty. Also why it is not on the wanted GPU.
    [[nodiscard]] const std::string& loadedOn() const noexcept { return loadedOn_; }
    [[nodiscard]] const std::string& fallbackReason() const noexcept { return fallbackReason_; }
    // Frees the memory of the model. Ignored while busy.
    void release();

private:
    void enter(State state);
    void ask();
    void answered(const language::LanguageModel::Answered& answer);
    void finish(Reply reply);

    operations::SceneOperations* operations_;
    std::unique_ptr<language::LanguageModel> model_;
    Answer answer_;

    State state_{State::Idle};
    std::chrono::steady_clock::time_point since_;
    std::string sentence_;
    language::Engine engine_;
    bool allNamesKnown_{true};  // to the model
    std::string loadedOn_;
    std::string fallbackReason_;
};

}  // namespace rtx::assistant
