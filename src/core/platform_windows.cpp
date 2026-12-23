// Windows implementation of core/native_handle.hpp and core/process.hpp.

#include "core/native_handle.hpp"
#include "core/process.hpp"

// clang-format off
#include <windows.h>
#include <psapi.h>  // needs windows.h first
// clang-format on

#include <string>

namespace rtx::core {

void closeNativeHandle(NativeHandle& handle) noexcept {
    if (handle.valid()) {
        ::CloseHandle(reinterpret_cast<HANDLE>(handle.value));  // NOLINT(performance-no-int-to-ptr)
        handle = {};
    }
}

void releaseImportedHandle(NativeHandle& handle) noexcept {
    closeNativeHandle(handle);  // an import does not take over the handle
}

std::filesystem::path executableDirectory() {
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const auto size = static_cast<DWORD>(buffer.size());
        const DWORD length = ::GetModuleFileNameW(nullptr, buffer.data(), size);
        if (length == 0) {
            return {};
        }
        if (length < size) {
            buffer.resize(length);
            return std::filesystem::path{buffer}.parent_path();
        }
        buffer.resize(buffer.size() * 2);  // truncated
    }
}

long residentMemoryMb() {
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    if (::K32GetProcessMemoryInfo(::GetCurrentProcess(), &counters, sizeof(counters)) == 0) {
        return 0;
    }
    return static_cast<long>(counters.WorkingSetSize / (std::size_t{1024} * 1024));
}

}  // namespace rtx::core
