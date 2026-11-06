#pragma once

#include "scene/mesh_loader.hpp"

namespace rtx::scene {

// Wavefront OBJ loader (rapidobj). All shapes are merged into one mesh; polygons are
// triangulated; normals, texture coordinates, materials and groups are ignored.
class ObjMeshLoader final : public MeshLoader {
public:
    [[nodiscard]] std::span<const std::string_view> extensions() const override;
    [[nodiscard]] std::expected<Mesh, core::Error>
    load(const std::filesystem::path& path) const override;
};

}  // namespace rtx::scene
