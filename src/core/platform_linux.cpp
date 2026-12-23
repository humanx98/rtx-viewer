// Linux implementation of core/native_handle.hpp and core/process.hpp.

#include "core/native_handle.hpp"
#include "core/process.hpp"

#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <string>
#include <system_error>

namespace rtx::core {

void closeNativeHandle(NativeHandle& handle) noexcept {
    if (handle.valid()) {
        ::close(static_cast<int>(handle.value));
        handle = {};
    }
}

void releaseImportedHandle(NativeHandle& handle) noexcept {
    handle = {};  // the importing API owns the file descriptor now
}

std::filesystem::path executableDirectory() {
    std::error_code ec;
    const auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? std::filesystem::path{} : exe.parent_path();
}

long residentMemoryMb() {
    std::ifstream status("/proc/self/status");
    std::string line;
    while (std::getline(status, line)) {
        if (line.starts_with("VmRSS:")) {
            long kb = 0;
            if (std::sscanf(line.c_str() + 6, "%ld", &kb) == 1) {  // NOLINT(cert-err34-c)
                return kb / 1024;
            }
        }
    }
    return 0;
}

}  // namespace rtx::core
