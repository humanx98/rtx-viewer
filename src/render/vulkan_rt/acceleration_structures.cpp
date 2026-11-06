#include "render/vulkan_rt/acceleration_structures.hpp"

#include <algorithm>
#include <cstring>

namespace rtx::render::vulkan_rt {

using vulkan_common::BufferDesc;
using vulkan_common::createBuffer;
using vulkan_common::flushBuffer;
using vulkan_common::oneTimeSubmit;
using vulkan_common::unwrap;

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

}  // namespace

SceneAccel::~SceneAccel() { destroy(); }

std::expected<void, core::Error> SceneAccel::create(const Context& context) {
    ctx_ = context;
    RTX_VK_TRY(rebuildObjectTable());
    return rebuildTlas();
}

void SceneAccel::destroyObject(ObjectAccel& object) {
    if (object.blas) {
        ctx_.device.destroyAccelerationStructureKHR(object.blas, nullptr, *ctx_.dispatch);
        object.blas = vk::AccelerationStructureKHR{};
    }
    object.blasStorage.destroy(ctx_.allocator);
    object.vertices.destroy(ctx_.allocator);
    object.indices.destroy(ctx_.allocator);
}

void SceneAccel::destroyTlas() {
    if (tlas_) {
        ctx_.device.destroyAccelerationStructureKHR(tlas_, nullptr, *ctx_.dispatch);
        tlas_ = vk::AccelerationStructureKHR{};
    }
    tlasStorage_.destroy(ctx_.allocator);
    instances_.destroy(ctx_.allocator);
    tlasAddress_ = 0;
}

void SceneAccel::destroy() {
    if (!ctx_.device) {
        return;
    }
    destroyTlas();
    for (ObjectAccel& object : objects_) {
        destroyObject(object);
    }
    objects_.clear();
    objectTable_.destroy(ctx_.allocator);
    ctx_ = {};
}

std::expected<Buffer, core::Error>
SceneAccel::uploadDeviceBuffer(std::span<const std::byte> data, vk::BufferUsageFlags usage,
                               std::string_view what) {
    const Dispatch& d = *ctx_.dispatch;
    const vk::DeviceSize bytes = std::max<vk::DeviceSize>(data.size_bytes(), 16);

    RTX_VK_ASSIGN(Buffer staging,
                  createBuffer(ctx_.allocator, ctx_.device, d,
                               BufferDesc{.size = bytes,
                                          .usage = vk::BufferUsageFlagBits::eTransferSrc,
                                          .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
                                          .allocationFlags =
                                              VMA_ALLOCATION_CREATE_MAPPED_BIT |
                                              VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT},
                               "staging buffer"));
    if (!data.empty()) {
        std::memcpy(staging.mapped, data.data(), data.size_bytes());
    }
    auto result = [&]() -> std::expected<Buffer, core::Error> {
        RTX_VK_TRY(flushBuffer(ctx_.allocator, staging, "vmaFlushAllocation(staging)"));
        RTX_VK_ASSIGN(Buffer device,
                      createBuffer(ctx_.allocator, ctx_.device, d,
                                   BufferDesc{.size = bytes,
                                              .usage = usage |
                                                       vk::BufferUsageFlagBits::eTransferDst,
                                              .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE},
                                   what));
        const vk::Buffer dst = device.handle;
        const vk::Buffer src = staging.handle;
        auto submit = oneTimeSubmit(ctx_.device, d, ctx_.commandPool, ctx_.queue,
                                    [&](vk::CommandBuffer cmd) {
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

std::expected<void, core::Error> SceneAccel::buildBlas(ObjectAccel& object,
                                                       std::uint32_t triangleCount,
                                                       std::uint32_t vertexCount) {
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

    RTX_VK_ASSIGN(object.blasStorage,
                  createBuffer(ctx_.allocator, ctx_.device, d,
                               BufferDesc{.size = sizes.accelerationStructureSize,
                                          .usage = vk::BufferUsageFlagBits::
                                                       eAccelerationStructureStorageKHR |
                                                   vk::BufferUsageFlagBits::eShaderDeviceAddress,
                                          .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE},
                               "BLAS storage"));
    RTX_VK_ASSIGN(object.blas,
                  unwrap(ctx_.device.createAccelerationStructureKHR(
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

    auto submit = oneTimeSubmit(ctx_.device, d, ctx_.commandPool, ctx_.queue,
                                [&](vk::CommandBuffer cmd) {
                                    cmd.buildAccelerationStructuresKHR(build, rangePtr, d);
                                });
    scratch.destroy(ctx_.allocator);
    RTX_VK_TRY(submit);

    object.blasAddress = ctx_.device.getAccelerationStructureAddressKHR(
        vk::AccelerationStructureDeviceAddressInfoKHR{object.blas}, d);
    return {};
}

std::expected<void, core::Error> SceneAccel::rebuildObjectTable() {
    std::vector<ObjectGeometry> table;
    table.reserve(objects_.size());
    for (const ObjectAccel& object : objects_) {
        table.push_back(ObjectGeometry{.vertexAddress = object.vertices.address,
                                       .indexAddress = object.indices.address});
    }
    Buffer old = std::move(objectTable_);
    auto uploaded = uploadDeviceBuffer(std::as_bytes(std::span{table}),
                                       vk::BufferUsageFlagBits::eStorageBuffer |
                                           vk::BufferUsageFlagBits::eShaderDeviceAddress,
                                       "object table");
    old.destroy(ctx_.allocator);
    RTX_VK_ASSIGN(objectTable_, std::move(uploaded));
    return {};
}

std::expected<void, core::Error> SceneAccel::rebuildTlas() {
    const Dispatch& d = *ctx_.dispatch;
    destroyTlas();

    // Instances (host-visible build input; at least one entry so the address is valid).
    std::vector<vk::AccelerationStructureInstanceKHR> instances;
    instances.reserve(objects_.size());
    for (std::size_t i = 0; i < objects_.size(); ++i) {
        vk::AccelerationStructureInstanceKHR instance{};
        instance.transform = toTransform(objects_[i].placement);
        instance.setInstanceCustomIndex(static_cast<std::uint32_t>(i));
        instance.setMask(0xFF);
        instance.setInstanceShaderBindingTableRecordOffset(0);
        instance.setFlags(vk::GeometryInstanceFlagBitsKHR::eTriangleFacingCullDisable);
        instance.accelerationStructureReference = objects_[i].blasAddress;
        instances.push_back(instance);
    }
    const auto instanceCount = static_cast<std::uint32_t>(instances.size());
    const vk::DeviceSize instanceBytes =
        std::max<std::size_t>(instances.size(), 1) * sizeof(vk::AccelerationStructureInstanceKHR);
    RTX_VK_ASSIGN(instances_,
                  createBuffer(ctx_.allocator, ctx_.device, d,
                               BufferDesc{.size = instanceBytes,
                                          .usage = vk::BufferUsageFlagBits::
                                                       eAccelerationStructureBuildInputReadOnlyKHR |
                                                   vk::BufferUsageFlagBits::eShaderDeviceAddress,
                                          .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
                                          .allocationFlags =
                                              VMA_ALLOCATION_CREATE_MAPPED_BIT |
                                              VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT},
                               "TLAS instances"));
    if (!instances.empty()) {
        std::memcpy(instances_.mapped, instances.data(),
                    instances.size() * sizeof(vk::AccelerationStructureInstanceKHR));
    }
    RTX_VK_TRY(flushBuffer(ctx_.allocator, instances_, "vmaFlushAllocation(instances)"));

    const vk::AccelerationStructureGeometryInstancesDataKHR instancesData{
        VK_FALSE, vk::DeviceOrHostAddressConstKHR{instances_.address}};
    vk::AccelerationStructureGeometryKHR geometry{
        vk::GeometryTypeKHR::eInstances,
        vk::AccelerationStructureGeometryDataKHR{instancesData}};
    vk::AccelerationStructureBuildGeometryInfoKHR build{
        vk::AccelerationStructureTypeKHR::eTopLevel,
        vk::BuildAccelerationStructureFlagBitsKHR::ePreferFastTrace,
        vk::BuildAccelerationStructureModeKHR::eBuild,
        {},
        {},
        geometry};
    const vk::AccelerationStructureBuildSizesInfoKHR sizes =
        ctx_.device.getAccelerationStructureBuildSizesKHR(
            vk::AccelerationStructureBuildTypeKHR::eDevice, build, instanceCount, d);

    RTX_VK_ASSIGN(tlasStorage_,
                  createBuffer(ctx_.allocator, ctx_.device, d,
                               BufferDesc{.size = sizes.accelerationStructureSize,
                                          .usage = vk::BufferUsageFlagBits::
                                                       eAccelerationStructureStorageKHR |
                                                   vk::BufferUsageFlagBits::eShaderDeviceAddress,
                                          .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE},
                               "TLAS storage"));
    RTX_VK_ASSIGN(tlas_, unwrap(ctx_.device.createAccelerationStructureKHR(
                                    vk::AccelerationStructureCreateInfoKHR{
                                        {},
                                        tlasStorage_.handle,
                                        0,
                                        sizes.accelerationStructureSize,
                                        vk::AccelerationStructureTypeKHR::eTopLevel},
                                    nullptr, d),
                                "vkCreateAccelerationStructureKHR(TLAS)"));

    RTX_VK_ASSIGN(Buffer scratch,
                  createBuffer(ctx_.allocator, ctx_.device, d,
                               BufferDesc{.size = std::max<vk::DeviceSize>(sizes.buildScratchSize, 16),
                                          .usage = vk::BufferUsageFlagBits::eStorageBuffer |
                                                   vk::BufferUsageFlagBits::eShaderDeviceAddress,
                                          .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE,
                                          .alignment = ctx_.scratchAlignment},
                               "TLAS scratch"));
    build.dstAccelerationStructure = tlas_;
    build.scratchData = vk::DeviceOrHostAddressKHR{scratch.address};
    const vk::AccelerationStructureBuildRangeInfoKHR range{instanceCount, 0, 0, 0};
    const vk::AccelerationStructureBuildRangeInfoKHR* rangePtr = &range;

    auto submit = oneTimeSubmit(ctx_.device, d, ctx_.commandPool, ctx_.queue,
                                [&](vk::CommandBuffer cmd) {
                                    cmd.buildAccelerationStructuresKHR(build, rangePtr, d);
                                });
    scratch.destroy(ctx_.allocator);
    RTX_VK_TRY(submit);

    tlasAddress_ = ctx_.device.getAccelerationStructureAddressKHR(
        vk::AccelerationStructureDeviceAddressInfoKHR{tlas_}, d);
    return {};
}

std::expected<void, core::Error> SceneAccel::addObject(const scene::Mesh& mesh,
                                                       const glm::mat4& placement) {
    if (mesh.indices.size() < 3 || mesh.positions.empty()) {
        return core::makeError(core::ErrorCode::EmptyMesh, "mesh has no triangles");
    }
    constexpr auto kGeometryUsage =
        vk::BufferUsageFlagBits::eStorageBuffer |
        vk::BufferUsageFlagBits::eShaderDeviceAddress |
        vk::BufferUsageFlagBits::eAccelerationStructureBuildInputReadOnlyKHR;

    ObjectAccel object;
    object.placement = placement;
    auto result = [&]() -> std::expected<void, core::Error> {
        RTX_VK_ASSIGN(object.vertices,
                      uploadDeviceBuffer(std::as_bytes(std::span{mesh.positions}),
                                         kGeometryUsage, "vertex buffer"));
        RTX_VK_ASSIGN(object.indices,
                      uploadDeviceBuffer(std::as_bytes(std::span{mesh.indices}), kGeometryUsage,
                                         "index buffer"));
        return buildBlas(object, static_cast<std::uint32_t>(mesh.indices.size() / 3),
                         static_cast<std::uint32_t>(mesh.positions.size()));
    }();
    if (!result) {
        destroyObject(object);
        return result;
    }

    // Everything submitted so far has completed (one-time submits wait on fences), and the
    // renderer waits for each frame, so the old TLAS and table are no longer in use.
    (void)ctx_.device.waitIdle(*ctx_.dispatch);
    objects_.push_back(std::move(object));
    RTX_VK_TRY(rebuildObjectTable());
    return rebuildTlas();
}

}  // namespace rtx::render::vulkan_rt
