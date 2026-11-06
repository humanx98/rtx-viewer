#pragma once

#include "core/error.hpp"
#include "scene/mesh.hpp"

#include <expected>
#include <filesystem>
#include <span>
#include <string_view>

namespace rtx::scene {

// Mesh file loader interface. Additional formats are new implementations (constitution,
// Principle V). See specs/001-vulkan-rt-obj-viewer/contracts/mesh-loader.md.
class MeshLoader {
public:
    MeshLoader() = default;
    MeshLoader(const MeshLoader&) = delete;
    MeshLoader& operator=(const MeshLoader&) = delete;
    MeshLoader(MeshLoader&&) = delete;
    MeshLoader& operator=(MeshLoader&&) = delete;
    virtual ~MeshLoader() = default;

    // File extensions this loader accepts, lowercase without dot, e.g. {"obj"}.
    [[nodiscard]] virtual std::span<const std::string_view> extensions() const = 0;

    // Loads the whole file as one mesh. Thread-safe: may be called from a worker thread.
    [[nodiscard]] virtual std::expected<Mesh, core::Error>
    load(const std::filesystem::path& path) const = 0;
};

}  // namespace rtx::scene
