#pragma once

#include <cstdint>

namespace rtx::core {

// An operating system handle as plain data: a file descriptor on Linux, the value of a HANDLE on
// Windows. It has no destructor; the interface that passes it says who owns it. The owner ends its
// life with exactly one of the two functions below.
struct NativeHandle {
    std::intptr_t value{-1};

    [[nodiscard]] constexpr bool valid() const noexcept { return value != -1; }
    [[nodiscard]] constexpr bool operator==(const NativeHandle&) const noexcept = default;
};

// Closes a valid handle that no API has imported, and resets it.
void closeNativeHandle(NativeHandle& handle) noexcept;

// Ends the ownership after another API has imported the handle, and resets it. The import takes
// over a file descriptor, so nothing is closed on Linux; it does not take over a Windows handle,
// so that one is closed here.
void releaseImportedHandle(NativeHandle& handle) noexcept;

}  // namespace rtx::core
