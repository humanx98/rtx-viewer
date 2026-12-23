#include "scene/mesh_source.hpp"

#include <bit>
#include <system_error>

namespace rtx::scene {

MeshSource fileSource(const std::filesystem::path& path) {
    std::error_code ec;
    std::filesystem::path absolute = std::filesystem::absolute(path, ec);
    return FileSource{.path = ec ? path : absolute.lexically_normal()};
}

bool sameSource(const MeshSource& a, const MeshSource& b) {
    if (a == b) {
        return true;
    }
    std::error_code ec;  // set when a file does not exist
    return std::filesystem::equivalent(std::get<FileSource>(a).path, std::get<FileSource>(b).path,
                                       ec) &&
           !ec;
}

std::string describe(const MeshSource& source) {
    return std::visit([](const FileSource& file) { return file.path.string(); }, source);
}

std::uint64_t fingerprint(const Mesh& mesh) noexcept {
    // FNV-1a, 32 bits at a time.
    std::uint64_t hash = 0xCBF29CE484222325U;
    const auto mix = [&](std::uint32_t value) { hash = (hash ^ value) * 0x100000001B3U; };
    mix(static_cast<std::uint32_t>(mesh.positions.size()));
    for (const glm::vec3& p : mesh.positions) {
        mix(std::bit_cast<std::uint32_t>(p.x));
        mix(std::bit_cast<std::uint32_t>(p.y));
        mix(std::bit_cast<std::uint32_t>(p.z));
    }
    for (const std::uint32_t index : mesh.indices) {
        mix(index);
    }
    return hash;
}

}  // namespace rtx::scene
