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
    return replaceInstances({});
}

void SceneAccel::destroyMesh(MeshAccel& mesh) const {
    if (mesh.blas) {
        ctx_.device.destroyAccelerationStructureKHR(mesh.blas, nullptr, *ctx_.dispatch);
        mesh.blas = vk::AccelerationStructureKHR{};
    }
    mesh.blasStorage.destroy(ctx_.allocator);
    mesh.vertices.destroy(ctx_.allocator);
    mesh.indices.destroy(ctx_.allocator);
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
    for (MeshAccel& mesh : meshes_) {
        destroyMesh(mesh);
    }
    meshes_.clear();
    instances_.clear();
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

std::expected<void, core::Error> SceneAccel::buildBlas(MeshAccel& mesh, std::uint32_t triangleCount,
                                                       std::uint32_t vertexCount) {
    const Dispatch& d = *ctx_.dispatch;

    vk::AccelerationStructureGeometryTrianglesDataKHR triangles{
        vk::Format::eR32G32B32Sfloat,
        vk::DeviceOrHostAddressConstKHR{mesh.vertices.address},
        sizeof(glm::vec3),
        vertexCount - 1,
        vk::IndexType::eUint32,
        vk::DeviceOrHostAddressConstKHR{mesh.indices.address},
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
        mesh.blasStorage,
        createBuffer(ctx_.allocator, ctx_.device, d,
                     BufferDesc{.size = sizes.accelerationStructureSize,
                                .usage = vk::BufferUsageFlagBits::eAccelerationStructureStorageKHR |
                                         vk::BufferUsageFlagBits::eShaderDeviceAddress,
                                .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE},
                     "BLAS storage"));
    RTX_VK_ASSIGN(mesh.blas, unwrap(ctx_.device.createAccelerationStructureKHR(
                                        vk::AccelerationStructureCreateInfoKHR{
                                            {},
                                            mesh.blasStorage.handle,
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
    build.dstAccelerationStructure = mesh.blas;
    build.scratchData = vk::DeviceOrHostAddressKHR{scratch.address};
    const vk::AccelerationStructureBuildRangeInfoKHR range{triangleCount, 0, 0, 0};
    const vk::AccelerationStructureBuildRangeInfoKHR* rangePtr = &range;

    auto submit =
        oneTimeSubmit(ctx_.device, d, ctx_.commandPool, ctx_.queue, [&](vk::CommandBuffer cmd) {
            cmd.buildAccelerationStructuresKHR(build, rangePtr, d);
        });
    scratch.destroy(ctx_.allocator);
    RTX_VK_TRY(submit);

    mesh.blasAddress = ctx_.device.getAccelerationStructureAddressKHR(
        vk::AccelerationStructureDeviceAddressInfoKHR{mesh.blas}, d);
    return {};
}

std::expected<void, core::Error>
SceneAccel::createTopLevel(TopLevel& top, std::span<const MeshInstance> instances) const {
    const Dispatch& d = *ctx_.dispatch;

    std::vector<ObjectGeometry> table;
    // Host-visible build input; the buffer has room for at least one entry so that its address is
    // valid.
    std::vector<vk::AccelerationStructureInstanceKHR> entries;
    table.reserve(instances.size());
    entries.reserve(instances.size());
    for (const MeshInstance& instance : instances) {
        const MeshAccel* mesh = findMesh(instance.mesh);
        if (mesh == nullptr) {
            return core::makeError(
                core::ErrorCode::NotFound,
                std::format("the renderer has no mesh #{}", instance.mesh.value));
        }
        vk::AccelerationStructureInstanceKHR entry{};
        entry.transform = toTransform(instance.placement);
        entry.setInstanceCustomIndex(static_cast<std::uint32_t>(table.size()));
        entry.setMask(0xFF);
        entry.setInstanceShaderBindingTableRecordOffset(0);
        entry.setFlags(vk::GeometryInstanceFlagBitsKHR::eTriangleFacingCullDisable);
        entry.accelerationStructureReference = mesh->blasAddress;
        entries.push_back(entry);
        table.push_back(ObjectGeometry{.vertexAddress = mesh->vertices.address,
                                       .indexAddress = mesh->indices.address});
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
            BufferDesc{.size = std::max<std::size_t>(entries.size(), 1) *
                               sizeof(vk::AccelerationStructureInstanceKHR),
                       .usage =
                           vk::BufferUsageFlagBits::eAccelerationStructureBuildInputReadOnlyKHR |
                           vk::BufferUsageFlagBits::eShaderDeviceAddress,
                       .memoryUsage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
                       .allocationFlags = VMA_ALLOCATION_CREATE_MAPPED_BIT |
                                          VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT},
            "TLAS instances"));
    if (!entries.empty()) {
        std::memcpy(top.instances.mapped, entries.data(),
                    entries.size() * sizeof(vk::AccelerationStructureInstanceKHR));
    }
    RTX_VK_TRY(flushBuffer(ctx_.allocator, top.instances, "vmaFlushAllocation(instances)"));

    const TlasInput input{top.instances.address};
    const vk::AccelerationStructureBuildSizesInfoKHR sizes =
        ctx_.device.getAccelerationStructureBuildSizesKHR(
            vk::AccelerationStructureBuildTypeKHR::eDevice, input.build(),
            static_cast<std::uint32_t>(instances.size()), d);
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
    RTX_VK_TRY(buildTlas(top, instances.size()));
    top.address = ctx_.device.getAccelerationStructureAddressKHR(
        vk::AccelerationStructureDeviceAddressInfoKHR{top.tlas}, d);
    return {};
}

std::expected<void, core::Error> SceneAccel::buildTlas(const TopLevel& top,
                                                       std::size_t instanceCount) const {
    const Dispatch& d = *ctx_.dispatch;
    const TlasInput input{top.instances.address};
    vk::AccelerationStructureBuildGeometryInfoKHR build = input.build();
    build.dstAccelerationStructure = top.tlas;
    build.scratchData = vk::DeviceOrHostAddressKHR{top.scratch.address};
    const vk::AccelerationStructureBuildRangeInfoKHR range{
        static_cast<std::uint32_t>(instanceCount), 0, 0, 0};
    const vk::AccelerationStructureBuildRangeInfoKHR* rangePtr = &range;
    return oneTimeSubmit(ctx_.device, d, ctx_.commandPool, ctx_.queue, [&](vk::CommandBuffer cmd) {
        cmd.buildAccelerationStructuresKHR(build, rangePtr, d);
    });
}

const SceneAccel::MeshAccel* SceneAccel::findMesh(scene::MeshId id) const {
    const auto found = std::ranges::find(meshes_, id, &MeshAccel::id);
    return found == meshes_.end() ? nullptr : &*found;
}

std::expected<void, core::Error> SceneAccel::replaceInstances(std::vector<MeshInstance> instances) {
    TopLevel top;
    if (auto created = createTopLevel(top, instances); !created) {
        destroyTopLevel(top);
        return created;
    }
    std::swap(top, top_);
    destroyTopLevel(top);
    instances_ = std::move(instances);
    return {};
}

std::expected<void, core::Error> SceneAccel::addMesh(scene::MeshId id, const scene::Mesh& mesh) {
    if (mesh.indices.size() < 3 || mesh.positions.empty()) {
        return core::makeError(core::ErrorCode::EmptyMesh, "mesh has no triangles");
    }
    constexpr auto kGeometryUsage =
        vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eShaderDeviceAddress |
        vk::BufferUsageFlagBits::eAccelerationStructureBuildInputReadOnlyKHR;

    MeshAccel added;
    added.id = id;
    auto result = [&]() -> std::expected<void, core::Error> {
        RTX_VK_ASSIGN(added.vertices, uploadDeviceBuffer(std::as_bytes(std::span{mesh.positions}),
                                                         kGeometryUsage, "vertex buffer"));
        RTX_VK_ASSIGN(added.indices, uploadDeviceBuffer(std::as_bytes(std::span{mesh.indices}),
                                                        kGeometryUsage, "index buffer"));
        return buildBlas(added, static_cast<std::uint32_t>(mesh.indices.size() / 3),
                         static_cast<std::uint32_t>(mesh.positions.size()));
    }();
    if (!result) {
        destroyMesh(added);
        return result;
    }
    meshes_.push_back(std::move(added));
    return {};
}

std::expected<void, core::Error> SceneAccel::removeMesh(scene::MeshId id) {
    const auto found = std::ranges::find(meshes_, id, &MeshAccel::id);
    if (found == meshes_.end()) {
        return core::makeError(core::ErrorCode::NotFound,
                               std::format("the renderer has no mesh #{}", id.value));
    }
    std::vector<MeshInstance> rest = instances_;
    if (std::erase_if(rest, [&](const MeshInstance& i) { return i.mesh == id; }) > 0) {
        RTX_VK_TRY(replaceInstances(std::move(rest)));
    }
    destroyMesh(*found);
    meshes_.erase(found);
    return {};
}

std::expected<void, core::Error> SceneAccel::addInstances(std::span<const MeshInstance> instances) {
    std::vector<MeshInstance> all = instances_;
    all.insert(all.end(), instances.begin(), instances.end());
    std::ranges::sort(all, {}, &MeshInstance::id);
    return replaceInstances(std::move(all));
}

std::expected<void, core::Error> SceneAccel::setInstances(std::span<const MeshInstance> instances) {
    std::vector<MeshInstance> all{instances.begin(), instances.end()};
    std::ranges::sort(all, {}, &MeshInstance::id);
    return replaceInstances(std::move(all));
}

std::expected<void, core::Error> SceneAccel::removeInstance(scene::InstanceId id) {
    std::vector<MeshInstance> rest = instances_;
    if (std::erase_if(rest, [&](const MeshInstance& i) { return i.id == id; }) == 0) {
        return core::makeError(core::ErrorCode::NotFound,
                               std::format("the renderer has no instance #{}", id.value));
    }
    return replaceInstances(std::move(rest));
}

std::expected<void, core::Error> SceneAccel::setPlacement(scene::InstanceId id,
                                                          const glm::mat4& placement) {
    const auto found = std::ranges::find(instances_, id, &MeshInstance::id);
    if (found == instances_.end()) {
        return core::makeError(core::ErrorCode::NotFound,
                               std::format("the renderer has no instance #{}", id.value));
    }
    const auto build = [&](const glm::mat4& matrix) -> std::expected<void, core::Error> {
        auto* entries = static_cast<vk::AccelerationStructureInstanceKHR*>(top_.instances.mapped);
        const vk::TransformMatrixKHR transform = toTransform(matrix);
        std::memcpy(&entries[found - instances_.begin()].transform, &transform, sizeof(transform));
        RTX_VK_TRY(flushBuffer(ctx_.allocator, top_.instances, "vmaFlushAllocation(instances)"));
        return buildTlas(top_, instances_.size());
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
