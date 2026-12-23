#pragma once

#include "core/file_download.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rtx::speech {

struct ModelInfo {
    std::string name;          // file name without "ggml-" and ".bin"
    std::string note;          // short description; empty for files the viewer does not know
    std::uintmax_t bytes{0};   // exact size of the file; 0 when unknown
    bool installed{false};     // the file is there, for a known model with the exact size
    bool downloadable{false};  // known, with a download address

    [[nodiscard]] std::string fileName() const { return "ggml-" + name + ".bin"; }
};

// Known models, the recommended one first, then every other ggml-*.bin file in `directory` by name.
[[nodiscard]] std::vector<ModelInfo> listModels(const std::filesystem::path& directory);

[[nodiscard]] std::optional<std::size_t> findModel(std::span<const ModelInfo> models,
                                                   std::string_view name);

// The model to start with: the first installed one, else the recommended one.
[[nodiscard]] std::size_t defaultModel(std::span<const ModelInfo> models);

// Host and path of the downloads, for the user to see.
[[nodiscard]] std::string_view modelSource() noexcept;

// Where a downloadable model comes from, pinned to one revision, and where it is stored.
[[nodiscard]] core::RemoteFile remoteFile(const ModelInfo& model,
                                          const std::filesystem::path& directory);

}  // namespace rtx::speech
