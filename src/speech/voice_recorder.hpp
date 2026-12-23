#pragma once

#include "core/error.hpp"
#include "speech/audio_clip.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <string>

namespace rtx::speech {

// Records the default microphone. Every function returns at once; the device is opened and closed
// on a thread of the implementation (specs/008-assistant-panel/contracts/speech.md).
class VoiceRecorder {
public:
    enum class State : std::uint8_t { Idle, Starting, Recording };

    struct Status {
        State state{State::Idle};
        double seconds{0.0};
        float level{0.0F};       // recent peak, 0..1
        std::string microphone;  // name of the last device used; empty before the first use
    };

    VoiceRecorder() = default;
    VoiceRecorder(const VoiceRecorder&) = delete;
    VoiceRecorder& operator=(const VoiceRecorder&) = delete;
    VoiceRecorder(VoiceRecorder&&) = delete;
    VoiceRecorder& operator=(VoiceRecorder&&) = delete;
    virtual ~VoiceRecorder() = default;

    virtual void start() = 0;
    // Ends the recording. Has no effect when none is running.
    virtual void stop() = 0;
    [[nodiscard]] virtual Status status() const = 0;
    // The finished recording or the reason why there is none; exactly one per start().
    [[nodiscard]] virtual std::optional<std::expected<AudioClip, core::Error>> takeResult() = 0;
};

}  // namespace rtx::speech
