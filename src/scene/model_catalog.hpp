#pragma once

#include "core/error.hpp"

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace rtx::scene {

struct ModelEntry {
    std::string name;  // file name without extension
    std::filesystem::path path;
    bool sample{false};  // comes with the viewer
};

struct ModelFolders {
    std::filesystem::path assets;   // every model file in it, without sub-folders
    std::filesystem::path samples;  // only the files named below
    std::vector<std::string> sampleNames;
    std::vector<std::string> extensions;  // lowercase without dot, as in MeshLoader
};

// Finds models by name. The folders are read at every call, so new files are found at once.
class ModelCatalog {
public:
    explicit ModelCatalog(ModelFolders folders);

    // All models by name. A sample is left out when `assets` has a model with its name.
    [[nodiscard]] std::vector<ModelEntry> list() const;

    // The model with this name (sameName(); the exact case wins), with or without the extension.
    // The error names the available models.
    [[nodiscard]] std::expected<ModelEntry, core::Error> find(std::string_view name) const;

    [[nodiscard]] const std::filesystem::path& assetFolder() const noexcept {
        return folders_.assets;
    }

private:
    [[nodiscard]] bool isModelFile(const std::filesystem::path& path) const;

    ModelFolders folders_;
};

}  // namespace rtx::scene
