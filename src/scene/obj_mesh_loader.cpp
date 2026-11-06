#include "scene/obj_mesh_loader.hpp"

#include "scene/bounds.hpp"

#include <rapidobj/rapidobj.hpp>

#include <array>
#include <format>
#include <string>
#include <system_error>

namespace rtx::scene {

namespace {

constexpr std::array<std::string_view, 1> kExtensions = {"obj"};

[[nodiscard]] std::string fileName(const std::filesystem::path& path) {
    return path.filename().string();
}

[[nodiscard]] core::ErrorCode mapErrorCode(const rapidobj::Error& error, bool fileExists) {
    // rapidobj exposes its category only through make_error_code.
    if (error.code.category() ==
        rapidobj::make_error_code(rapidobj::rapidobj_errc::Success).category()) {
        switch (static_cast<rapidobj::rapidobj_errc>(error.code.value())) {
        case rapidobj::rapidobj_errc::IndexOutOfBoundsError:
            return core::ErrorCode::IndexOutOfRange;
        case rapidobj::rapidobj_errc::ParseError:
        case rapidobj::rapidobj_errc::LineTooLongError:
        case rapidobj::rapidobj_errc::TooFewIndicesError:
        case rapidobj::rapidobj_errc::TooManyIndicesError:
        case rapidobj::rapidobj_errc::TriangulationError:
            return core::ErrorCode::ParseError;
        default:
            return core::ErrorCode::FileRead;
        }
    }
    // std::errc / system errors: distinguish "not found" from other I/O failures.
    if (!fileExists || error.code == std::errc::no_such_file_or_directory) {
        return core::ErrorCode::FileNotFound;
    }
    return core::ErrorCode::FileRead;
}

[[nodiscard]] std::unexpected<core::Error> loadError(const std::filesystem::path& path,
                                                     const rapidobj::Error& error,
                                                     bool fileExists) {
    const core::ErrorCode code = mapErrorCode(error, fileExists);
    std::string message = std::format("{}: {}", fileName(path), error.code.message());
    if (error.line_num > 0) {
        message += std::format(" (line {})", error.line_num);
    }
    return core::makeError(code, std::move(message));
}

}  // namespace

std::span<const std::string_view> ObjMeshLoader::extensions() const { return kExtensions; }

std::expected<Mesh, core::Error> ObjMeshLoader::load(const std::filesystem::path& path) const {
    std::error_code ec;
    const bool exists = std::filesystem::is_regular_file(path, ec) && !ec;
    if (!exists) {
        return core::makeError(core::ErrorCode::FileNotFound,
                               std::format("{}: file not found", fileName(path)));
    }

    // Materials are ignored entirely (a missing or broken .mtl must not fail the load).
    // Note: rapidobj::Triangulate() dereferences the (empty) material id array when the
    // material library is ignored (rapidobj v1.1), so polygons are fan-triangulated below.
    rapidobj::Result result = rapidobj::ParseFile(path, rapidobj::MaterialLibrary::Ignore());
    if (result.error) {
        return loadError(path, result.error, exists);
    }

    Mesh mesh;
    const auto& positions = result.attributes.positions;
    if (positions.size() % 3 != 0) {
        return core::makeError(core::ErrorCode::ParseError,
                               std::format("{}: malformed vertex data", fileName(path)));
    }
    const std::size_t vertexCount = positions.size() / 3;
    mesh.positions.reserve(vertexCount);
    for (std::size_t i = 0; i < vertexCount; ++i) {
        mesh.positions.emplace_back(positions[3 * i], positions[3 * i + 1],
                                    positions[3 * i + 2]);
    }

    std::size_t triangleCount = 0;
    for (const rapidobj::Shape& shape : result.shapes) {
        for (const std::uint8_t n : shape.mesh.num_face_vertices) {
            triangleCount += n >= 3 ? static_cast<std::size_t>(n - 2) : 0;
        }
    }
    mesh.indices.reserve(3 * triangleCount);

    const auto checkedIndex = [&](const rapidobj::Index& index)
        -> std::expected<std::uint32_t, core::Error> {
        if (index.position_index < 0 ||
            static_cast<std::size_t>(index.position_index) >= vertexCount) {
            return core::makeError(
                core::ErrorCode::IndexOutOfRange,
                std::format("{}: face index {} outside the vertex list ({} vertices)",
                            fileName(path), index.position_index, vertexCount));
        }
        return static_cast<std::uint32_t>(index.position_index);
    };

    for (const rapidobj::Shape& shape : result.shapes) {
        const auto& faceIndices = shape.mesh.indices;
        std::size_t cursor = 0;
        for (const std::uint8_t n : shape.mesh.num_face_vertices) {
            if (cursor + n > faceIndices.size()) {
                return core::makeError(core::ErrorCode::ParseError,
                                       std::format("{}: malformed face data", fileName(path)));
            }
            // Fan triangulation: (v0, vk, vk+1) for k = 1 .. n-2.
            if (n >= 3) {
                const auto i0 = checkedIndex(faceIndices[cursor]);
                if (!i0) {
                    return std::unexpected(i0.error());
                }
                for (std::size_t k = 1; k + 1 < n; ++k) {
                    const auto i1 = checkedIndex(faceIndices[cursor + k]);
                    const auto i2 = checkedIndex(faceIndices[cursor + k + 1]);
                    if (!i1) {
                        return std::unexpected(i1.error());
                    }
                    if (!i2) {
                        return std::unexpected(i2.error());
                    }
                    mesh.indices.push_back(*i0);
                    mesh.indices.push_back(*i1);
                    mesh.indices.push_back(*i2);
                }
            }
            cursor += n;
        }
    }

    if (mesh.indices.size() < 3 || mesh.indices.size() % 3 != 0) {
        return core::makeError(
            core::ErrorCode::EmptyMesh,
            std::format("{}: contains no renderable geometry (no faces)", fileName(path)));
    }

    const Aabb bounds = computeAabb(mesh);
    if (!(bounds.largestExtent() > 0.0F)) {
        return core::makeError(
            core::ErrorCode::DegenerateMesh,
            std::format("{}: contains no renderable geometry (zero extent)", fileName(path)));
    }

    return mesh;
}

}  // namespace rtx::scene
