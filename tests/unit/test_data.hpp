#pragma once

#include <filesystem>
#include <string_view>

namespace rtx::test {

[[nodiscard]] inline std::filesystem::path dataFile(std::string_view name) {
    return std::filesystem::path{RTX_TEST_DATA_DIR} / name;
}

}  // namespace rtx::test
