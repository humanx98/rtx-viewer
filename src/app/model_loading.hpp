#pragma once

#include "core/error.hpp"
#include "scene/mesh.hpp"
#include "scene/mesh_loader.hpp"

#include <expected>
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>

namespace rtx::app {

// Native "Open OBJ" dialog (nativefiledialog-extended). Blocks until the dialog closes.
// Returns nullopt when the user cancels; Error{Dialog} on a dialog failure.
[[nodiscard]] std::expected<std::optional<std::filesystem::path>, core::Error> openObjDialog();

// Initializes / shuts down the dialog library once per process.
[[nodiscard]] std::expected<void, core::Error> initDialogs();
void shutdownDialogs();

// Parses a mesh file on a worker thread. The main loop keeps drawing (with a loading overlay)
// and polls ready(); take() returns the result once.
class ModelLoad {
public:
    ModelLoad(std::filesystem::path path, const scene::MeshLoader& loader);
    ModelLoad(const ModelLoad&) = delete;
    ModelLoad& operator=(const ModelLoad&) = delete;
    ModelLoad(ModelLoad&&) = delete;
    ModelLoad& operator=(ModelLoad&&) = delete;
    ~ModelLoad();

    [[nodiscard]] bool ready() const;
    [[nodiscard]] std::expected<std::shared_ptr<const scene::Mesh>, core::Error> take();

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }
    [[nodiscard]] const std::string& fileName() const noexcept { return fileName_; }

private:
    std::filesystem::path path_;
    std::string fileName_;
    std::future<std::expected<std::shared_ptr<const scene::Mesh>, core::Error>> future_;
    std::jthread thread_;
};

}  // namespace rtx::app
