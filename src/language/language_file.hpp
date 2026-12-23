#pragma once

#include "core/file_download.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The files that the language model needs: the program that runs it and the model itself.
namespace rtx::language {

struct ModelFile {
    std::string name;          // file name without ".gguf"
    std::string note;          // short description; empty for files the viewer does not know
    std::uintmax_t bytes{0};   // exact size of the file
    bool installed{false};     // the file is there, for a known model with the exact size
    bool downloadable{false};  // known, with a download address

    [[nodiscard]] std::string fileName() const { return name + ".gguf"; }
};

// Known models, the recommended one first, then every other *.gguf file in `directory` by name.
[[nodiscard]] std::vector<ModelFile> listModels(const std::filesystem::path& directory);

[[nodiscard]] std::optional<std::size_t> findModel(std::span<const ModelFile> models,
                                                   std::string_view name);

// The model to start with: the first installed one, else the recommended one.
[[nodiscard]] std::size_t defaultModel(std::span<const ModelFile> models);

// Where a downloadable model comes from, pinned to one revision, and where it is stored.
[[nodiscard]] core::RemoteFile remoteFile(const ModelFile& model,
                                          const std::filesystem::path& directory);

// The release archive of llama.cpp for this platform, stored in `directory`.
[[nodiscard]] core::RemoteFile serverArchive(const std::filesystem::path& directory);

// Folder for the unpacked archive of the pinned build, and the program in it.
[[nodiscard]] std::filesystem::path serverFolder(const std::filesystem::path& directory);
[[nodiscard]] std::filesystem::path serverProgram(const std::filesystem::path& directory);

// Arguments of `tar` that unpack `archive` into the existing folder `target`.
[[nodiscard]] std::vector<std::string> unpackArguments(const std::filesystem::path& archive,
                                                       const std::filesystem::path& target);

}  // namespace rtx::language
