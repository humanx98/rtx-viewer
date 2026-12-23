#pragma once

#include "core/error.hpp"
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
// gl_InstanceCustomIndexEXT); mirrors `ObjectGeometry` in rt_common.glsl.
struct ObjectGeometry {
    std::uint64_t vertexAddress;
    std::uint64_t indexAddress;
};
static_assert(sizeof(ObjectGeometry) == 16);

// One BLAS per object and a TLAS over all objects, in the order of their ids. The TLAS is built
// from scratch on every change (feature 001, R6; feature 010, R6). All one-time GPU work is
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

    // Uploads the mesh, builds its BLAS and rebuilds the object table and the TLAS.
    [[nodiscard]] std::expected<void, core::Error>
    addObject(scene::ObjectId id, const scene::Mesh& mesh, const glm::mat4& placement);
    // Rebuilds the object table and the TLAS without the object and frees its geometry.
    [[nodiscard]] std::expected<void, core::Error> removeObject(scene::ObjectId id);
    // Builds the TLAS again in place; geometry, object table and buffers stay.
    [[nodiscard]] std::expected<void, core::Error> setPlacement(scene::ObjectId id,
                                                                const glm::mat4& placement);

    [[nodiscard]] vk::DeviceAddress tlasAddress() const noexcept { return top_.address; }
    [[nodiscard]] vk::DeviceAddress objectTableAddress() const noexcept {
        return top_.objectTable.address;
    }
    [[nodiscard]] std::size_t objectCount() const noexcept { return objects_.size(); }

private:
    struct ObjectAccel {
        scene::ObjectId id;
        Buffer vertices;
        Buffer indices;
        Buffer blasStorage;
        vk::AccelerationStructureKHR blas;
        vk::DeviceAddress blasAddress{0};
        glm::mat4 placement{1.0F};
    };
    // Everything that depends on the list of objects. The buffer sizes depend only on their number.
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
    buildBlas(ObjectAccel& object, std::uint32_t triangleCount, std::uint32_t vertexCount);
    // Creates and builds the top level for `objects_`; the present one stays when this fails.
    [[nodiscard]] std::expected<void, core::Error> replaceTopLevel();
    [[nodiscard]] std::expected<void, core::Error> createTopLevel(TopLevel& top) const;
    // Builds the TLAS from the instance buffer.
    [[nodiscard]] std::expected<void, core::Error> buildTlas(const TopLevel& top) const;
    void destroyObject(ObjectAccel& object) const;
    void destroyTopLevel(TopLevel& top) const;

    Context ctx_;
    std::vector<ObjectAccel> objects_;
    TopLevel top_;
};

}  // namespace rtx::render::vulkan_common
