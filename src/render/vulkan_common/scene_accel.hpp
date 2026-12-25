#pragma once

#include "core/error.hpp"
#include "render/renderer.hpp"
#include "render/vulkan_common/vk_internal.hpp"
#include "scene/mesh.hpp"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace rtx::render::vulkan_common {

// Entry of the object table read by the closest-hit shader (indexed by
// gl_InstanceCustomIndexEXT); mirrors `ObjectGeometry` in rt_uniforms.glsl. There is one per
// instance; instances of the same mesh have the same addresses.
struct ObjectGeometry {
    std::uint64_t vertexAddress;
    std::uint64_t indexAddress;
};
static_assert(sizeof(ObjectGeometry) == 16);

// One BLAS per mesh and a TLAS over all instances, in the order of their ids. The TLAS is built
// from scratch on every change (feature 001, R6; feature 010, R6 and R10). All one-time GPU work is
// submitted and waited for here, never inside the measured frame. The caller makes sure that no
// frame is in flight during a change. A change that fails leaves everything as it was.
class SceneAccel {
public:
    struct Context {
        vk::Device device;
        const Dispatch* dispatch{nullptr};
        VmaAllocator allocator{nullptr};
        vk::CommandPool commandPool;
        vk::Queue queue;
        vk::DeviceSize scratchAlignment{1};
    };

    SceneAccel() = default;
    SceneAccel(const SceneAccel&) = delete;
    SceneAccel& operator=(const SceneAccel&) = delete;
    SceneAccel(SceneAccel&&) = delete;
    SceneAccel& operator=(SceneAccel&&) = delete;
    ~SceneAccel();

    // Builds an empty TLAS so that rendering an empty scene follows the same path.
    [[nodiscard]] std::expected<void, core::Error> create(const Context& context);
    void destroy();

    // Uploads the mesh and builds its BLAS. The TLAS stays as it is.
    [[nodiscard]] std::expected<void, core::Error> addMesh(scene::MeshId id,
                                                           const scene::Mesh& mesh);
    // Frees the geometry, after rebuilding the TLAS without the instances of the mesh.
    [[nodiscard]] std::expected<void, core::Error> removeMesh(scene::MeshId id);
    // These three rebuild the object table and the TLAS.
    [[nodiscard]] std::expected<void, core::Error>
    addInstances(std::span<const MeshInstance> instances);
    [[nodiscard]] std::expected<void, core::Error>
    setInstances(std::span<const MeshInstance> instances);
    [[nodiscard]] std::expected<void, core::Error> removeInstance(scene::InstanceId id);
    // Builds the TLAS again in place; geometry, object table and buffers stay.
    [[nodiscard]] std::expected<void, core::Error> setPlacement(scene::InstanceId id,
                                                                const glm::mat4& placement);

    [[nodiscard]] vk::DeviceAddress tlasAddress() const noexcept { return top_.address; }
    [[nodiscard]] vk::DeviceAddress objectTableAddress() const noexcept {
        return top_.objectTable.address;
    }

private:
    struct MeshAccel {
        scene::MeshId id;
        Buffer vertices;
        Buffer indices;
        Buffer blasStorage;
        vk::AccelerationStructureKHR blas;
        vk::DeviceAddress blasAddress{0};
    };
    // Everything that depends on the list of instances. The buffer sizes depend only on their
    // number.
    struct TopLevel {
        Buffer objectTable;
        Buffer instances;
        Buffer storage;
        Buffer scratch;
        vk::AccelerationStructureKHR tlas;
        vk::DeviceAddress address{0};
    };

    [[nodiscard]] std::expected<Buffer, core::Error>
    uploadDeviceBuffer(std::span<const std::byte> data, vk::BufferUsageFlags usage,
                       std::string_view what) const;
    [[nodiscard]] std::expected<void, core::Error>
    buildBlas(MeshAccel& mesh, std::uint32_t triangleCount, std::uint32_t vertexCount);
    // Creates and builds the top level for `instances`, which then replace the present ones. When
    // this fails, both stay as they were.
    [[nodiscard]] std::expected<void, core::Error>
    replaceInstances(std::vector<MeshInstance> instances);
    [[nodiscard]] std::expected<void, core::Error>
    createTopLevel(TopLevel& top, std::span<const MeshInstance> instances) const;
    // Builds the TLAS from the instance buffer.
    [[nodiscard]] std::expected<void, core::Error> buildTlas(const TopLevel& top,
                                                             std::size_t instanceCount) const;
    [[nodiscard]] const MeshAccel* findMesh(scene::MeshId id) const;
    void destroyMesh(MeshAccel& mesh) const;
    void destroyTopLevel(TopLevel& top) const;

    Context ctx_;
    std::vector<MeshAccel> meshes_;
    std::vector<MeshInstance> instances_;  // by id, like the entries of the top level
    TopLevel top_;
};

}  // namespace rtx::render::vulkan_common
