#pragma once

#include "core/compute_device.hpp"
#include "core/error.hpp"
#include "speech/audio_clip.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>

namespace rtx::speech {

enum class Language : std::uint8_t { Ukrainian, English, Auto };

// The model and the device it runs on.
struct Engine {
    std::filesystem::path modelFile;
    std::string modelName;
    core::ComputeDevice device;

    [[nodiscard]] bool operator==(const Engine&) const = default;
};

struct TranscriptionRequest {
    AudioClip clip;
    Engine engine;
    Language language{Language::Ukrainian};
    std::string prompt;  // hint with the user's terms; may be empty
};

struct Transcript {
    std::string text;  // trimmed; may be empty
    double audioSeconds{0.0};
    double recognitionSeconds{0.0};  // without loading the model
    std::string model;
    std::string device;    // the device that was really used
    std::string language;  // code, e.g. "uk"; the detected one for Language::Auto
    int promptTokens{0};
    int promptLimit{0};  // beyond it the first terms are ignored
};

// Turns recordings into text. Every function returns at once; the work is done in order on a thread
// of the implementation (specs/008-assistant-panel/contracts/speech.md).
class Transcriber {
public:
    struct LoadStarted {};
    struct Loaded {
        double seconds{0.0};
        std::string device;
        std::string fallbackReason;  // set when the CPU replaces the chosen GPU
    };
    struct LoadFailed {
        core::Error error;
    };
    struct Finished {
        Transcript transcript;
    };
    struct Failed {
        core::Error error;
    };
    using Event = std::variant<LoadStarted, Loaded, LoadFailed, Finished, Failed>;

    Transcriber() = default;
    Transcriber(const Transcriber&) = delete;
    Transcriber& operator=(const Transcriber&) = delete;
    Transcriber(Transcriber&&) = delete;
    Transcriber& operator=(Transcriber&&) = delete;
    virtual ~Transcriber() = default;

    // Loads the model unless it is loaded already.
    virtual void prepare(const Engine& engine) = 0;
    // Gives exactly one Finished or Failed event.
    virtual void transcribe(TranscriptionRequest request) = 0;
    // Frees the model and its memory after the work queued so far.
    virtual void release() = 0;
    [[nodiscard]] virtual std::optional<Event> takeEvent() = 0;
};

}  // namespace rtx::speech
