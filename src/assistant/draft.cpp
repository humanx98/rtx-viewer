#include "assistant/draft.hpp"

#include <format>
#include <utility>

namespace rtx::assistant {

std::string continuation(std::string_view current, std::string_view addition) {
    constexpr std::string_view kSpace = " \t\r\n";
    const bool needsSpace =
        !current.empty() && !addition.empty() && !kSpace.contains(current.back());
    return (needsSpace ? " " : "") + std::string{addition};
}

bool applyPending(Draft& draft) {
    if (draft.pending.empty()) {
        return false;
    }
    for (PendingTranscript& transcript : draft.pending) {
        draft.text += continuation(draft.text, transcript.text);
        draft.phrases.push_back(std::move(transcript.phrase));
    }
    draft.pending.clear();
    return true;
}

std::string describe(const Phrase& phrase) {
    return std::format("{:.1f} s recognised in {:.2f} s, {}, {}, {}", phrase.audioSeconds,
                       phrase.recognitionSeconds, phrase.device, phrase.model, phrase.language);
}

}  // namespace rtx::assistant
