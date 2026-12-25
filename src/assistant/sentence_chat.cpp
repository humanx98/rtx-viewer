#include "assistant/sentence_chat.hpp"

#include "assistant/replies.hpp"
#include "assistant/simple_mode.hpp"
#include "core/log.hpp"
#include "scene/names.hpp"

#include <algorithm>
#include <format>
#include <span>
#include <utility>
#include <variant>
#include <vector>

namespace rtx::assistant {

namespace {

template <class... Fs>
struct Overloaded : Fs... {
    using Fs::operator()...;
};

}  // namespace

SentenceChat::SentenceChat(operations::SceneOperations& operations,
                           std::unique_ptr<language::LanguageModel> model, Answer answer)
    : operations_(&operations), model_(std::move(model)), answer_(std::move(answer)) {}

void SentenceChat::enter(State state) {
    state_ = state;
    since_ = std::chrono::steady_clock::now();
}

double SentenceChat::seconds() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - since_).count();
}

void SentenceChat::finish(Reply reply) {
    enter(State::Idle);
    answer_(std::move(reply));
}

std::optional<std::string> SentenceChat::refusal(std::string_view sentence) const {
    if (busy()) {
        return "The previous message is still being worked on; send this one afterwards";
    }
    if (scene::characterCount(sentence) > kLongestSentence) {
        return std::format("The message is too long: at most {} characters", kLongestSentence);
    }
    return std::nullopt;
}

void SentenceChat::run(std::string_view sentence, language::Engine engine) {
    sentence_ = sentence;
    engine_ = std::move(engine);
    enter(State::Waiting);
}

void SentenceChat::stop() {
    if (state_ == State::Idle || state_ == State::Running) {
        return;
    }
    model_->cancel();
    finish(failure("Stopped. Nothing was changed."));
}

void SentenceChat::release() {
    if (!busy()) {
        model_->release();
    }
}

void SentenceChat::ask() {
    // The names as they are after everything that was asked for before.
    const SceneText names = describeNames(operations_->scene(), operations_->catalog().list());
    allNamesKnown_ = names.complete;
    language::Question question = makeQuestion(names.text, sentence_);
    question.engine = engine_;
    model_->ask(std::move(question));
    enter(State::Thinking);
}

void SentenceChat::update() {
    if (state_ == State::Waiting && operations_->idle()) {
        ask();
    }
    using L = language::LanguageModel;
    while (auto event = model_->takeEvent()) {
        std::visit(Overloaded{
                       [&](const L::LoadStarted&) {
                           if (busy()) {
                               enter(State::Loading);
                           }
                       },
                       [&](const L::Loaded& loaded) {
                           core::logInfo("Language model loaded on {} in {:.2f} s", loaded.device,
                                         loaded.seconds);
                           loadedOn_ = loaded.device;
                           fallbackReason_ = loaded.fallbackReason;
                           if (busy()) {
                               enter(State::Thinking);
                           }
                       },
                       [&](const L::Answered& answer) { answered(answer); },
                       [&](const L::Failed& failed) {
                           finish(failure(failed.error.message + ". Nothing was changed."));
                       },
                       [&](const L::Released&) {
                           core::logInfo("Language model released");
                           loadedOn_.clear();
                       },
                   },
                   *event);
    }
}

void SentenceChat::answered(const language::LanguageModel::Answered& answer) {
    core::logInfo("Language model: {:.2f} s, {} tokens read, {} written", answer.seconds,
                  answer.promptTokens, answer.answerTokens);
    auto understood = parseUnderstood(answer.text);
    if (!understood) {
        finish(
            failure(std::format("The answer of the language model cannot be used: {}. Nothing was "
                                "changed.",
                                understood.error())));
        return;
    }
    if (const auto* refusal = std::get_if<Refusal>(&*understood); refusal != nullptr) {
        finish(describe(*refusal, allNamesKnown_));
        return;
    }
    auto& wanted = std::get<std::vector<operations::Operation>>(*understood);
    const bool clears = std::ranges::any_of(wanted, [](const operations::Operation& operation) {
        return std::holds_alternative<operations::ClearScene>(operation);
    });
    if (clears && !canMeanClear(sentence_)) {
        core::logWarn("The language model wanted to clear the scene without being asked");
        finish(describe(Refusal::Unclear, allNamesKnown_));
        return;
    }
    enter(State::Running);
    const std::vector<operations::Operation> all = wanted;
    // An undo in it reaches back to changes before it.
    const bool undoes = std::ranges::any_of(wanted, [](const operations::Operation& operation) {
        return std::holds_alternative<operations::Undo>(operation);
    });
    const scene::UndoGroup group = operations_->newGroup();
    operations_->submitBatch(
        std::move(wanted), group,
        [this, all, group, undoes](const std::vector<operations::Step>& steps) {
            Reply reply = describe(steps, std::span{all}.subspan(steps.size()));
            if (const std::size_t count = operations::countChanges(steps); count > 0) {
                reply.changes =
                    Changes{.count = count, .mark = undoes ? 0 : operations_->newestChange(group)};
            }
            finish(std::move(reply));
        });
}

}  // namespace rtx::assistant
