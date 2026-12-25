#include "ui/messages.hpp"

#include <algorithm>
#include <utility>

namespace rtx::ui {

void MessageLog::add(std::string message) {
    showError(message);
    messages_.insert(messages_.begin(), std::move(message));
}

void MessageLog::clear() {
    messages_.clear();
    over_.clear();
}

void MessageLog::show(OverPicture message) {
    // The same again, such as an error in every frame, only starts anew.
    std::erase_if(over_, [&](const OverPicture& old) { return old.text == message.text; });
    over_.insert(over_.begin(), std::move(message));
    if (over_.size() > kMostOverPicture) {
        over_.resize(kMostOverPicture);
    }
}

std::span<const MessageLog::OverPicture> MessageLog::overPicture(double now) {
    for (OverPicture& message : over_) {
        if (!message.since) {
            message.since = now;
        }
    }
    std::erase_if(over_, [&](const OverPicture& message) {
        return now - *message.since > (message.error ? kErrorSeconds : kNoteSeconds);
    });
    return over_;
}

void MessageLog::dismiss(std::size_t index) {
    if (index < over_.size()) {
        over_.erase(over_.begin() + static_cast<std::ptrdiff_t>(index));
    }
}

}  // namespace rtx::ui
