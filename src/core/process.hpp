#pragma once

#include <filesystem>

namespace rtx::core {

// Directory of the running executable; empty when it cannot be determined.
[[nodiscard]] std::filesystem::path executableDirectory();

// Resident memory of this process in MB; 0 when unavailable.
[[nodiscard]] long residentMemoryMb();

}  // namespace rtx::core
