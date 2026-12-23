#pragma once

#include <expected>
#include <string>
#include <string_view>
#include <utility>

namespace rtx::core {

// Recoverable failure categories. Every fallible operation in the project returns
// std::expected<T, Error>; exceptions and process termination are reserved for unrecoverable
// states (constitution, Principle I).
enum class ErrorCode {
    FileNotFound,
    FileRead,
    ParseError,
    IndexOutOfRange,
    EmptyMesh,
    DegenerateMesh,
    NoCapableDevice,
    Vulkan,
    Dialog,
    Hip,              // HIP / HIPRT runtime failure: "<api call> failed: <error name>"
    Interop,          // external memory / semaphore handover failure (GPU frame path)
    Process,          // a child process could not be started
    Audio,            // microphone or audio file failure
    Speech,           // speech model or recognition failure
    Language,         // language model or its server failed
    Network,          // no connection to a local server, or it broke
    InvalidArgument,  // a value the user gave cannot be used
    NotFound,         // no object or model with the given name
    Busy,             // not possible at this moment, but later
    FileWrite,
};

struct Error {
    ErrorCode code;
    std::string message;  // human-readable; load errors include the file name
};

[[nodiscard]] constexpr std::string_view toString(ErrorCode code) noexcept {
    switch (code) {
    case ErrorCode::FileNotFound:
        return "file not found";
    case ErrorCode::FileRead:
        return "file read error";
    case ErrorCode::ParseError:
        return "parse error";
    case ErrorCode::IndexOutOfRange:
        return "index out of range";
    case ErrorCode::EmptyMesh:
        return "empty mesh";
    case ErrorCode::DegenerateMesh:
        return "degenerate mesh";
    case ErrorCode::NoCapableDevice:
        return "no capable device";
    case ErrorCode::Vulkan:
        return "Vulkan error";
    case ErrorCode::Dialog:
        return "dialog error";
    case ErrorCode::Hip:
        return "HIP error";
    case ErrorCode::Interop:
        return "interop error";
    case ErrorCode::Process:
        return "process error";
    case ErrorCode::Audio:
        return "audio error";
    case ErrorCode::Speech:
        return "speech error";
    case ErrorCode::Language:
        return "language model error";
    case ErrorCode::Network:
        return "network error";
    case ErrorCode::InvalidArgument:
        return "invalid argument";
    case ErrorCode::NotFound:
        return "not found";
    case ErrorCode::Busy:
        return "busy";
    case ErrorCode::FileWrite:
        return "file write error";
    }
    return "unknown error";
}

[[nodiscard]] inline std::unexpected<Error> makeError(ErrorCode code, std::string message) {
    return std::unexpected(Error{.code = code, .message = std::move(message)});
}

}  // namespace rtx::core
