#include "ui/chat_view.hpp"

#include <algorithm>
#include <format>
#include <variant>

namespace rtx::ui {

namespace {

[[nodiscard]] const assistant::Reply* replyOfTurn(const assistant::ChatEntry& entry) {
    const auto* reply = std::get_if<assistant::Reply>(&entry);
    return reply != nullptr && reply->turn != 0 ? reply : nullptr;
}

}  // namespace

bool isFolded(std::span<const assistant::ChatEntry> history, std::size_t index) {
    const assistant::Reply* detail = replyOfTurn(history[index]);
    if (detail == nullptr || !detail->detail) {
        return false;
    }
    for (const assistant::ChatEntry& later : history.subspan(index + 1)) {
        // Turns follow each other, so nothing of this one comes after a newer one.
        if (const assistant::Reply* reply = replyOfTurn(later); reply != nullptr) {
            if (reply->turn > detail->turn) {
                return false;
            }
            if (reply->turn == detail->turn && !reply->detail) {
                return true;
            }
        }
    }
    return false;
}

std::vector<std::size_t> foldedUnder(std::span<const assistant::ChatEntry> history,
                                     std::size_t index) {
    std::vector<std::size_t> result;
    const assistant::Reply* answer = replyOfTurn(history[index]);
    if (answer == nullptr || answer->detail) {
        return result;
    }
    for (std::size_t i = index; i-- > 0;) {
        if (const assistant::Reply* reply = replyOfTurn(history[i]); reply != nullptr) {
            if (reply->turn < answer->turn) {
                break;
            }
            if (reply->turn == answer->turn && reply->detail) {
                result.push_back(i);
            }
        }
    }
    std::ranges::reverse(result);
    return result;
}

std::string describe(const assistant::Changes& changes) {
    return std::format("{} change{}{}", changes.count, changes.count == 1 ? "" : "s",
                       changes.undone ? ", taken back" : "");
}

bool canTakeBack(const assistant::Changes& changes, std::uint64_t newest) noexcept {
    return !changes.undone && changes.mark != 0 && changes.mark == newest;
}

std::string copyText(const assistant::ChatEntry& entry) {
    if (const auto* message = std::get_if<assistant::Message>(&entry); message != nullptr) {
        return message->text;
    }
    return assistant::plainText(std::get<assistant::Reply>(entry));
}

}  // namespace rtx::ui
