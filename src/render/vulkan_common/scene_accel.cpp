#include "render/vulkan_common/scene_accel.hpp"

#include <algorithm>
#include <cstring>
#include <format>
#include <tuple>
#include <utility>

namespace rtx::render::vulkan_common {

namespace {

[[nodiscard]] vk::TransformMatrixKHR toTransform(const glm::mat4& m) {
    // glm is column-major (m[col][row]); VkTransformMatrixKHR is a 3x4 row-major matrix.
    vk::TransformMatrixKHR t{};
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            t.matrix[static_cast<std::size_t>(r)][static_cast<std::size_t>(c)] = m[c][r];
        }
    }
    return t;
}

// Description of a TLAS build. Sizes and builds must agree on it, also on the flags.
class TlasInput {
public:
    explicit TlasInput(vk::DeviceAddress instances)
        : geometry_{vk::GeometryTypeKHR::eInstances,
                    vk::AccelerationStructureGeometryDataKHR{
                        vk::AccelerationStructureGeometryInstancesDataKHR{
                            VK_FALSE, vk::DeviceOrHostAddressConstKHR{instances}}}} {}

    // Refers to this object.
    [[nodiscard]] vk::AccelerationStructureBuildGeometryInfoKHR build() const {
        return {vk::AccelerationStructureTypeKHR::eTopLevel,
                vk::BuildAccelerationStructureFlagBitsKHR::ePreferFastTrace,
                vk::BuildAccelerationStructureModeKHR::eBuild,
                {},
                {},
                geometry_};
    }

private:
    vk::AccelerationStructureGeometryKHR geometry_;
};

}  // namespace

SceneAccel::~SceneAccel() {
    destroy();
}

std::expected<void, core::Error> SceneAccel::create(const Context& context) {
    ctx_ = context;
    return replaceTopLevel();
}

void SceneAccel::destroyObject(ObjectAccel& object) const {
    if (object.blas) {
        ctx_.device.destroyAccelerationStructureKHR(object.blas, nullptr, *ctx_.dispatch);
        object.blas = vk::AccelerationStructureKHR{};
    }
    object.blasStorage.destroy(ctx_.allocator);
    object.vertices.destroy(ctx_.allocator);
    object.indices.destroy(ctx_.allocator);
}

void SceneAccel::destroyTopLevel(TopLevel& top) const {
    if (top.tlas) {
        ctx_.device.destroyAccelerationStructureKHR(top.tlas, nullptr, *ctx_.dispatch);
        top.tlas = vk::AccelerationStructureKHR{};
    }
    top.scratch.destroy(ctx_.allocator);
    top.storage.destroy(ctx_.allocator);
    top.instances.destroy(ctx_.allocator);
    top.objectTable.destroy(ctx_.allocator);
    top.address = 0;
}

void SceneAccel::destroy() {
    if (!ctx_.device) {
        return;
    }
    destroyTopLevel(top_);
    for (ObjectAccel& object : objects_) {
        destroyObject(object);
    }
    objects_.clear();
    ctx_ = {};
}

std::expected<Buffer, core::Error> SceneAccel::uploadDeviceBuffer(std::span<const std::byte> data,
                                                                  vk::BufferUsageFlags usage,
                                                                  std::string_view what) const {
    const Dispatch& d = *ctx_.dispatch;
    const vk::DeviceSize bytes = std::max<vk::DeviceSize>(data.size_bytes(), 16);

    RTX_VK_ASSIGN(
        Buffer staging,
        createBuffer(
            ctx_.allocator, ctx_.device, d,
            BufferDesc{.size = bytes,
                       .usage = vk::BufferUsageFlagBits::eTransferSrc,
                       .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
                       .allocationFlags = VMA_ALLOCATION_CREATE_MAPPED_BIT |
                                          VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT},
            "staging buffer"));
    if (!data.empty()) {
        std::memcpy(staging.mapped, data.data(), data.size_bytes());
    }
    auto result = [&]() -> std::expected<Buffer, core::Error> {
        RTX_VK_TRY(flushBuffer(ctx_.allocator, staging, "vmaFlushAllocation(staging)"));
        RTX_VK_ASSIGN(
            Buffer device,
            createBuffer(ctx_.allocator, ctx_.device, d,
                         BufferDesc{.size = bytes,
                                    .usage = usage | vk::BufferUsageFlagBits::eTransferDst,
                                    .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE},
                         what));
        const vk::Buffer dst = device.handle;
        const vk::Buffer src = staging.handle;
        auto submit =
            oneTimeSubmit(ctx_.device, d, ctx_.commandPool, ctx_.queue, [&](vk::CommandBuffer cmd) {
                cmd.copyBuffer(src, dst, vk::BufferCopy{0, 0, bytes}, d);
            });
        if (!submit) {
            device.destroy(ctx_.allocator);
            return std::unexpected(submit.error());
        }
        return device;
    }();
    staging.destroy(ctx_.allocator);
    return result;
}

std::expected<void, core::Error>
SceneAccel::buildBlas(ObjectAccel& object, std::uint32_t triangleCount, std::uint32_t vertexCount) {
    const Dispatch& d = *ctx_.dispatch;

    vk::AccelerationStructureGeometryTrianglesDataKHR triangles{
        vk::Format::eR32G32B32Sfloat,
        vk::DeviceOrHostAddressConstKHR{object.vertices.address},
        sizeof(glm::vec3),
        vertexCount - 1,
        vk::IndexType::eUint32,
        vk::DeviceOrHostAddressConstKHR{object.indices.address},
        {}};
    vk::AccelerationStructureGeometryKHR geometry{
        vk::GeometryTypeKHR::eTriangles, vk::AccelerationStructureGeometryDataKHR{triangles},
        vk::GeometryFlagBitsKHR::eOpaque};
    vk::AccelerationStructureBuildGeometryInfoKHR build{
        vk::AccelerationStructureTypeKHR::eBottomLevel,
        vk::BuildAccelerationStructureFlagBitsKHR::ePreferFastTrace,
        vk::BuildAccelerationStructureModeKHR::eBuild,
        {},
        {},
        geometry};

    const vk::AccelerationStructureBuildSizesInfoKHR sizes =
        ctx_.device.getAccelerationStructureBuildSizesKHR(
            vk::AccelerationStructureBuildTypeKHR::eDevice, build, triangleCount, d);

    RTX_VK_ASSIGN(
        object.blasStorage,
        createBuffer(ctx_.allocator, ctx_.device, d,
                     BufferDesc{.size = sizes.accelerationStructureSize,
                                .usage = vk::BufferUsageFlagBits::eAccelerationStructureStorageKHR |
                                         vk::BufferUsageFlagBits::eShaderDeviceAddress,
                                .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE},
                     "BLAS storage"));
    RTX_VK_ASSIGN(object.blas, unwrap(ctx_.device.createAccelerationStructureKHR(
                                          vk::AccelerationStructureCreateInfoKHR{
                                              {},
                                              object.blasStorage.handle,
                                              0,
                                              sizes.accelerationStructureSize,
                                              vk::AccelerationStructureTypeKHR::eBottomLevel},
                                          nullptr, d),
                                      "vkCreateAccelerationStructureKHR(BLAS)"));

    RTX_VK_ASSIGN(Buffer scratch,
                  createBuffer(ctx_.allocator, ctx_.device, d,
                               BufferDesc{.size = sizes.buildScratchSize,
                                          .usage = vk::BufferUsageFlagBits::eStorageBuffer |
                                                   vk::BufferUsageFlagBits::eShaderDeviceAddress,
                                          .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE,
                                          .alignment = ctx_.scratchAlignment},
                               "BLAS scratch"));
    build.dstAccelerationStructure = object.blas;
    build.scratchData = vk::DeviceOrHostAddressKHR{scratch.address};
    const vk::AccelerationStructureBuildRangeInfoKHR range{triangleCount, 0, 0, 0};
    const vk::AccelerationStructureBuildRangeInfoKHR* rangePtr = &range;

    auto submit =
        oneTimeSubmit(ctx_.device, d, ctx_.commandPool, ctx_.queue, [&](vk::CommandBuffer cmd) {
            cmd.buildAccelerationStructuresKHR(build, rangePtr, d);
        });
    scratch.destroy(ctx_.allocator);
    RTX_VK_TRY(submit);

    object.blasAddress = ctx_.device.getAccelerationStructureAddressKHR(
        vk::AccelerationStructureDeviceAddressInfoKHR{object.blas}, d);
    return {};
}

std::expected<void, core::Error> SceneAccel::createTopLevel(TopLevel& top) const {
    const Dispatch& d = *ctx_.dispatch;

    std::vector<ObjectGeometry> table;
    // Host-visible build input; the buffer has room for at least one entry so that its address is
    // valid.
    std::vector<vk::AccelerationStructureInstanceKHR> instances;
    table.reserve(objects_.size());
    instances.reserve(objects_.size());
    for (const ObjectAccel& object : objects_) {
        vk::AccelerationStructureInstanceKHR instance{};
        instance.transform = toTransform(object.placement);
        instance.setInstanceCustomIndex(static_cast<std::uint32_t>(table.size()));
        instance.setMask(0xFF);
        instance.setInstanceShaderBindingTableRecordOffset(0);
        instance.setFlags(vk::GeometryInstanceFlagBitsKHR::eTriangleFacingCullDisable);
        instance.accelerationStructureReference = object.blasAddress;
        instances.push_back(instance);
        table.push_back(ObjectGeometry{.vertexAddress = object.vertices.address,
                                       .indexAddress = object.indices.address});
    }
    RTX_VK_ASSIGN(top.objectTable,
                  uploadDeviceBuffer(std::as_bytes(std::span{table}),
                                     vk::BufferUsageFlagBits::eStorageBuffer |
                                         vk::BufferUsageFlagBits::eShaderDeviceAddress,
                                     "object table"));
    RTX_VK_ASSIGN(
        top.instances,
        createBuffer(
            ctx_.allocator, ctx_.device, d,
            BufferDesc{.size = std::max<std::size_t>(instances.size(), 1) *
                               sizeof(vk::AccelerationStructureInstanceKHR),
                       .usage =
                           vk::BufferUsageFlagBits::eAccelerationStructureBuildInputReadOnlyKHR |
                           vk::BufferUsageFlagBits::eShaderDeviceAddress,
                       .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
                       .allocationFlags = VMA_ALLOCATION_CREATE_MAPPED_BIT |
                                          VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT},
            "TLAS instances"));
    if (!instances.empty()) {
        std::memcpy(top.instances.mapped, instances.data(),
                    instances.size() * sizeof(vk::AccelerationStructureInstanceKHR));
    }
    RTX_VK_TRY(flushBuffer(ctx_.allocator, top.instances, "vmaFlushAllocation(instances)"));

    const TlasInput input{top.instances.address};
    const vk::AccelerationStructureBuildSizesInfoKHR sizes =
        ctx_.device.getAccelerationStructureBuildSizesKHR(
            vk::AccelerationStructureBuildTypeKHR::eDevice, input.build(),
            static_cast<std::uint32_t>(objects_.size()), d);
    RTX_VK_ASSIGN(
        top.storage,
        createBuffer(ctx_.allocator, ctx_.device, d,
                     BufferDesc{.size = sizes.accelerationStructureSize,
                                .usage = vk::BufferUsageFlagBits::eAccelerationStructureStorageKHR |
                                         vk::BufferUsageFlagBits::eShaderDeviceAddress,
                                .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE},
                     "TLAS storage"));
    RTX_VK_ASSIGN(top.tlas, unwrap(ctx_.device.createAccelerationStructureKHR(
                                       vk::AccelerationStructureCreateInfoKHR{
                                           {},
                                           top.storage.handle,
                                           0,
                                           sizes.accelerationStructureSize,
                                           vk::AccelerationStructureTypeKHR::eTopLevel},
                                       nullptr, d),
                                   "vkCreateAccelerationStructureKHR(TLAS)"));
    RTX_VK_ASSIGN(
        top.scratch,
        createBuffer(ctx_.allocator, ctx_.device, d,
                     BufferDesc{.size = std::max<vk::DeviceSize>(sizes.buildScratchSize, 16),
                                .usage = vk::BufferUsageFlagBits::eStorageBuffer |
                                         vk::BufferUsageFlagBits::eShaderDeviceAddress,
                                .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE,
                                .alignment = ctx_.scratchAlignment},
                     "TLAS scratch"));
    RTX_VK_TRY(buildTlas(top));
    top.address = ctx_.device.getAccelerationStructureAddressKHR(
        vk::AccelerationStructureDeviceAddressInfoKHR{top.tlas}, d);
    return {};
}

std::expected<void, core::Error> SceneAccel::buildTlas(const TopLevel& top) const {
    const Dispatch& d = *ctx_.dispatch;
    const TlasInput input{top.instances.address};
    vk::AccelerationStructureBuildGeometryInfoKHR build = input.build();
    build.dstAccelerationStructure = top.tlas;
    build.scratchData = vk::DeviceOrHostAddressKHR{top.scratch.address};
    const vk::AccelerationStructureBuildRangeInfoKHR range{
        static_cast<std::uint32_t>(objects_.size()), 0, 0, 0};
    const vk::AccelerationStructureBuildRangeInfoKHR* rangePtr = &range;
    return oneTimeSubmit(ctx_.device, d, ctx_.commandPool, ctx_.queue, [&](vk::CommandBuffer cmd) {
        cmd.buildAccelerationStructuresKHR(build, rangePtr, d);
    });
}

std::expected<void, core::Error> SceneAccel::replaceTopLevel() {
    TopLevel top;
    if (auto created = createTopLevel(top); !created) {
        destroyTopLevel(top);
        return created;
    }
    std::swap(top, top_);
    destroyTopLevel(top);
    return {};
}

std::expected<void, core::Error> SceneAccel::addObject(scene::ObjectId id, const scene::Mesh& mesh,
                                                       const glm::mat4& placement) {
    if (mesh.indices.size() < 3 || mesh.positions.empty()) {
        return core::makeError(core::ErrorCode::EmptyMesh, "mesh has no triangles");
    }
    constexpr auto kGeometryUsage =
        vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eShaderDeviceAddress |
        vk::BufferUsageFlagBits::eAccelerationStructureBuildInputReadOnlyKHR;

    ObjectAccel object;
    object.id = id;
    object.placement = placement;
    auto result = [&]() -> std::expected<void, core::Error> {
        RTX_VK_ASSIGN(object.vertices, uploadDeviceBuffer(std::as_bytes(std::span{mesh.positions}),
                                                          kGeometryUsage, "vertex buffer"));
        RTX_VK_ASSIGN(object.indices, uploadDeviceBuffer(std::as_bytes(std::span{mesh.indices}),
                                                         kGeometryUsage, "index buffer"));
        return buildBlas(object, static_cast<std::uint32_t>(mesh.indices.size() / 3),
                         static_cast<std::uint32_t>(mesh.positions.size()));
    }();
    if (!result) {
        destroyObject(object);
        return result;
    }

    const auto place = objects_.insert(std::ranges::upper_bound(objects_, id, {}, &ObjectAccel::id),
                                       std::move(object));
    if (auto replaced = replaceTopLevel(); !replaced) {
        destroyObject(*place);
        objects_.erase(place);
        return replaced;
    }
    return {};
}

std::expected<void, core::Error> SceneAccel::removeObject(scene::ObjectId id) {
    const auto found = std::ranges::find(objects_, id, &ObjectAccel::id);
    if (found == objects_.end()) {
        return core::makeError(core::ErrorCode::NotFound,
                               std::format("the renderer has no object #{}", id.value));
    }
    ObjectAccel object = std::move(*found);
    const auto place = objects_.erase(found);
    if (auto replaced = replaceTopLevel(); !replaced) {
        objects_.insert(place, std::move(object));
        return replaced;
    }
    destroyObject(object);
    return {};
}

std::expected<void, core::Error> SceneAccel::setPlacement(scene::ObjectId id,
                                                          const glm::mat4& placement) {
    const auto found = std::ranges::find(objects_, id, &ObjectAccel::id);
    if (found == objects_.end()) {
        return core::makeError(core::ErrorCode::NotFound,
                               std::format("the renderer has no object #{}", id.value));
    }
    const auto build = [&](const glm::mat4& matrix) -> std::expected<void, core::Error> {
        auto* instances = static_cast<vk::AccelerationStructureInstanceKHR*>(top_.instances.mapped);
        const vk::TransformMatrixKHR transform = toTransform(matrix);
        std::memcpy(&instances[found - objects_.begin()].transform, &transform, sizeof(transform));
        RTX_VK_TRY(flushBuffer(ctx_.allocator, top_.instances, "vmaFlushAllocation(instances)"));
        return buildTlas(top_);
    };
    if (auto built = build(placement); !built) {
        std::ignore =
            build(found->placement);  // the previous placement; the first error is reported
        return built;
    }
    found->placement = placement;
    return {};
}

}  // namespace rtx::render::vulkan_common
