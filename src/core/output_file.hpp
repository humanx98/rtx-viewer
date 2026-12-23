#pragma once

#include "core/random_key.hpp"

#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>

namespace rtx::core {

// A temporary file for what a program prints; it is removed with this object.
class OutputFile {
public:
    explicit OutputFile(std::string_view kind)
        : path_(std::filesystem::temp_directory_path() /
                std::format("rtx-viewer-{}-{}.log", kind, randomKey())) {}
    OutputFile(const OutputFile&) = delete;
    OutputFile& operator=(const OutputFile&) = delete;
    OutputFile(OutputFile&&) = delete;
    OutputFile& operator=(OutputFile&&) = delete;
    ~OutputFile() {
        std::error_code ec;
        std::filesystem::remove(path_, ec);
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }
    [[nodiscard]] std::string text() const {
        std::ifstream in(path_, std::ios::binary);
        return {std::istreambuf_iterator<char>{in}, {}};
    }

private:
    std::filesystem::path path_;
};

}  // namespace rtx::core
