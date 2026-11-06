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

namespace rtx::render::vulkan_rt {

using vulkan_common::Buffer;
using vulkan_common::Dispatch;

// Entry of the object table read by the closest-hit shader (indexed by
// gl_InstanceCustomIndexEXT); mirrors `ObjectGeometry` in rt_common.glsl.
struct ObjectGeometry {
    std::uint64_t vertexAddress;
    std::uint64_t indexAddress;
};
static_assert(sizeof(ObjectGeometry) == 16);

// One BLAS per object and a TLAS over all objects, rebuilt from scratch on every add
// (research R6). All one-time GPU work is submitted and waited for here, never inside the
// measured frame.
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

    // Uploads the mesh, builds its BLAS, appends it to the object table and rebuilds the TLAS.
    [[nodiscard]] std::expected<void, core::Error> addObject(const scene::Mesh& mesh,
                                                             const glm::mat4& placement);

    [[nodiscard]] vk::DeviceAddress tlasAddress() const noexcept { return tlasAddress_; }
    [[nodiscard]] vk::DeviceAddress objectTableAddress() const noexcept {
        return objectTable_.address;
    }
    [[nodiscard]] std::size_t objectCount() const noexcept { return objects_.size(); }

private:
    struct ObjectAccel {
        Buffer vertices;
        Buffer indices;
        Buffer blasStorage;
        vk::AccelerationStructureKHR blas;
        vk::DeviceAddress blasAddress{0};
        glm::mat4 placement{1.0F};
    };

    [[nodiscard]] std::expected<Buffer, core::Error>
    uploadDeviceBuffer(std::span<const std::byte> data, vk::BufferUsageFlags usage,
                       std::string_view what);
    [[nodiscard]] std::expected<void, core::Error> buildBlas(ObjectAccel& object,
                                                             std::uint32_t triangleCount,
                                                             std::uint32_t vertexCount);
    [[nodiscard]] std::expected<void, core::Error> rebuildObjectTable();
    [[nodiscard]] std::expected<void, core::Error> rebuildTlas();
    void destroyObject(ObjectAccel& object);
    void destroyTlas();

    Context ctx_;
    std::vector<ObjectAccel> objects_;
    Buffer objectTable_;
    Buffer instances_;
    Buffer tlasStorage_;
    vk::AccelerationStructureKHR tlas_;
    vk::DeviceAddress tlasAddress_{0};
};

}  // namespace rtx::render::vulkan_rt
