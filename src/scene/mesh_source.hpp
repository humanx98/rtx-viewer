#pragma once

#include "scene/mesh.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <variant>

namespace rtx::scene {

struct FileSource {
    std::filesystem::path path;  // absolute, see fileSource()

    [[nodiscard]] bool operator==(const FileSource&) const = default;
};

// Where a mesh came from, so that it can be made again after its memory was released. Meshes that
// do not come from a file get an alternative of their own.
using MeshSource = std::variant<FileSource>;

[[nodiscard]] MeshSource fileSource(const std::filesystem::path& path);

// For messages: the full path of a file.
[[nodiscard]] std::string describe(const MeshSource& source);

// Tells whether two meshes have the same content.
[[nodiscard]] std::uint64_t fingerprint(const Mesh& mesh) noexcept;

}  // namespace rtx::scene
