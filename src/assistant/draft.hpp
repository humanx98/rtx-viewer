#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace rtx::assistant {

// What the user should know about one recognised recording.
struct Phrase {
    double audioSeconds{0.0};
    double recognitionSeconds{0.0};
    std::string model;
    std::string device;
    std::string language;
};

struct PendingTranscript {
    std::string text;
    Phrase phrase;
};

// The text in the input field. While the user edits, the UI library works on its own copy of the
// text, so transcripts wait in `pending` until the panel adds them.
struct Draft {
    std::string text;
    std::vector<Phrase> phrases;  // the recordings that `text` contains
    std::vector<PendingTranscript> pending;
};

// `addition` with a space in front when `current` needs one (spec FR-007).
[[nodiscard]] std::string continuation(std::string_view current, std::string_view addition);

// Adds the pending transcripts to the end of the text, in order. Returns whether there were any.
bool applyPending(Draft& draft);

// "4.2 s recognised in 0.61 s, AMD Radeon RX 6800M, large-v3-turbo-q5_0, uk"
[[nodiscard]] std::string describe(const Phrase& phrase);

}  // namespace rtx::assistant
