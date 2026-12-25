#include "render/hiprt/hiprt_renderer.hpp"

#include "core/log.hpp"
#include "core/process.hpp"
#include "render/backend_registry.hpp"
#include "render/device_selection.hpp"
#include "render/hiprt/hip_platform.hpp"
#include "render/hiprt/hip_runtime.hpp"
#include "render/hiprt/hiprt_internal.hpp"
#include "render/hiprt/support.hpp"

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace rtx::render::hiprt {

extern const std::string_view kNormalsKernelSource;  // generated from kernels/hiprt/normals.h

namespace {

// Host mirrors of the kernel structs (kernels/hiprt/normals.h).
struct ObjectGeometry {
    const float* positions;
    const std::uint32_t* indices;
};

struct FrameParams {
    glm::mat4 viewInverse;
    glm::mat4 projInverse;
    hiprtScene scene;
    void* output;
    const ObjectGeometry* objects;
    std::uint32_t width;
    std::uint32_t height;
    alignas(16) glm::vec4 background;
    hiprtGlobalStackBuffer stack;
};
static_assert(sizeof(FrameParams) == 192);
static_assert(offsetof(FrameParams, background) == 160);
static_assert(offsetof(FrameParams, stack) == 176);

constexpr std::uint32_t kStackSize = 64;  // entries per thread (global part)

constexpr std::uint32_t kBlockSize = 8;
constexpr glm::vec4 kBackground{0.1F, 0.1F, 0.1F, 1.0F};
constexpr const char* kModuleName = "rtx_normals";
constexpr const char* kKernelName = "normalsKernel";

// Creates `dir` when missing and checks that a file can be created in it.
[[nodiscard]] bool ensureWritableDirectory(const std::filesystem::path& dir) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec && !std::filesystem::is_directory(dir, ec)) {
        return false;
    }
    const std::filesystem::path probe = dir / ".rtx-write-probe";
    {
        std::ofstream file(probe, std::ios::out | std::ios::trunc);
        if (!file) {
            return false;
        }
    }
    std::filesystem::remove(probe, ec);
    return true;
}

[[nodiscard]] hiprtBuildOptions highQualityBuild() noexcept {
    hiprtBuildOptions options{};
    options.buildFlags = hiprtBuildFlagBitPreferHighQualityBuild;  // "prefer fast trace"
    options.batchBuildMaxPrimCount = 0;
    return options;
}

// Device memory owned by value; freed on destruction.
class DeviceBuffer {
public:
    DeviceBuffer() = default;
    DeviceBuffer(const DeviceBuffer&) = delete;
    DeviceBuffer& operator=(const DeviceBuffer&) = delete;
    DeviceBuffer(DeviceBuffer&& other) noexcept : ptr_(other.ptr_), size_(other.size_) {
        other.ptr_ = nullptr;
        other.size_ = 0;
    }
    DeviceBuffer& operator=(DeviceBuffer&& other) noexcept {
        if (this != &other) {
            free();
            ptr_ = other.ptr_;
            size_ = other.size_;
            other.ptr_ = nullptr;
            other.size_ = 0;
        }
        return *this;
    }
    ~DeviceBuffer() { free(); }

    [[nodiscard]] std::expected<void, core::Error> allocate(std::size_t bytes,
                                                            std::string_view what) {
        free();
        if (bytes == 0) {
            return {};
        }
        RTX_HIP_TRY(oroMalloc(&ptr_, bytes), what);
        size_ = bytes;
        return {};
    }
    [[nodiscard]] std::expected<void, core::Error>
    upload(const void* data, std::size_t bytes, std::string_view what, std::size_t offset = 0) {
        void* const target = static_cast<std::byte*>(ptr_) + offset;
        // The HIP API takes a non-const source pointer; the data is only read.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
        RTX_HIP_TRY(oroMemcpyHtoD(target, const_cast<void*>(data), bytes), what);
        return {};
    }
    void free() noexcept {
        if (ptr_ != nullptr) {
            (void)oroFree(ptr_);
            ptr_ = nullptr;
            size_ = 0;
        }
    }
    [[nodiscard]] void* get() const noexcept { return ptr_; }
    [[nodiscard]] std::size_t size() const noexcept { return size_; }

private:
    void* ptr_{nullptr};
    std::size_t size_{0};
};

struct HiprtMesh {
    scene::MeshId id;
    DeviceBuffer positions;
    DeviceBuffer indices;
    std::uint32_t vertexCount{0};
    std::uint32_t triangleCount{0};
    hiprtGeometry geometry{nullptr};
};

// Everything that depends on the list of instances. The sizes depend only on their number.
struct TopLevel {
    hiprtScene scene{nullptr};  // null for an empty scene
    DeviceBuffer instances;
    DeviceBuffer frames;
    DeviceBuffer objectTable;
    DeviceBuffer temp;
};

[[nodiscard]] hiprtFrameMatrix toFrame(const glm::mat4& placement) noexcept {
    hiprtFrameMatrix frame{};
    const auto m = frameMatrix(placement);
    std::memcpy(&frame.matrix[0][0], m.data(), sizeof(float) * m.size());
    frame.time = 0.0F;
    return frame;
}

[[nodiscard]] hiprtSceneBuildInput sceneInput(const TopLevel& top, std::uint32_t count) noexcept {
    hiprtSceneBuildInput input{};
    input.instanceCount = count;
    input.frameCount = count;
    input.frameType = hiprtFrameTypeMatrix;
    input.instances = top.instances.get();
    input.instanceFrames = top.frames.get();
    return input;
}

class HiprtRenderer final : public Renderer {
public:
    HiprtRenderer() = default;
    HiprtRenderer(const HiprtRenderer&) = delete;
    HiprtRenderer& operator=(const HiprtRenderer&) = delete;
    HiprtRenderer(HiprtRenderer&&) = delete;
    HiprtRenderer& operator=(HiprtRenderer&&) = delete;
    ~HiprtRenderer() override { shutdown(); }

    [[nodiscard]] std::expected<void, core::Error> init(std::uint32_t deviceId);

    [[nodiscard]] std::string_view name() const override { return "HIPRT"; }
    [[nodiscard]] const DeviceInfo& device() const override { return info_; }
    [[nodiscard]] std::expected<void, core::Error>
    addMesh(scene::MeshId id, std::shared_ptr<const scene::Mesh> geometry) override;
    [[nodiscard]] std::expected<void, core::Error> removeMesh(scene::MeshId id) override;
    [[nodiscard]] std::expected<void, core::Error>
    addInstances(std::span<const MeshInstance> instances) override;
    [[nodiscard]] std::expected<void, core::Error>
    setInstances(std::span<const MeshInstance> instances) override;
    [[nodiscard]] std::expected<void, core::Error> removeInstance(scene::InstanceId id) override;
    [[nodiscard]] std::expected<void, core::Error>
    setPlacement(scene::InstanceId id, const glm::mat4& placement) override;
    [[nodiscard]] std::expected<RenderResult, core::Error>
    render(const CameraData& camera, Extent2D extent, const FrameSync* sync) override;
    [[nodiscard]] std::expected<void, core::Error>
    attachSharedFrame(std::span<const SharedFrameHandle> slots) override;
    void detachSharedFrame() override;

private:
    [[nodiscard]] std::expected<void, core::Error> buildKernel();
    // Creates and builds the top level for `instances`, which then replace the present ones. When
    // this fails, both stay as they were.
    [[nodiscard]] std::expected<void, core::Error>
    replaceInstances(std::vector<MeshInstance> instances);
    [[nodiscard]] std::expected<void, core::Error>
    createTopLevel(TopLevel& top, std::span<const MeshInstance> instances) const;
    // Builds the scene from the instance and frame buffers.
    [[nodiscard]] std::expected<void, core::Error> buildScene(const TopLevel& top,
                                                              std::size_t instanceCount) const;
    [[nodiscard]] std::expected<void, core::Error> ensureExtent(Extent2D extent);
    void destroyTopLevel(TopLevel& top) const noexcept;
    [[nodiscard]] const HiprtMesh* findMesh(scene::MeshId id) const;
    void destroyMesh(HiprtMesh& mesh) noexcept;
    void shutdown() noexcept;

    DeviceInfo info_;
    oroCtx ctx_{nullptr};  // primary context of the device, owned by HipRuntime
    oroStream stream_{nullptr};
    hiprtContext context_{nullptr};
    oroModule module_{nullptr};
    oroFunction function_{nullptr};
    oroEvent start_{nullptr};
    oroEvent stop_{nullptr};
    hiprtGlobalStackBuffer stack_{};
    bool stackCreated_{false};

    std::vector<HiprtMesh> meshes_;
    std::vector<MeshInstance> instances_;  // by id, like the entries of the top level
    TopLevel top_;

    DeviceBuffer params_;
    DeviceBuffer output_;
    std::vector<glm::vec4> host_;  // CPU-visible copy of the frame (frame contract)
    Extent2D extent_{};

    // GPU frame path: the viewport's slots imported into HIP, plus the two timelines.
    struct ImportedSlot {
        oroExternalMemory_t memory{nullptr};
        void* pointer{nullptr};
        std::uint64_t bytes{0};
        Extent2D extent;
    };
    std::vector<ImportedSlot> importedSlots_;
    oroExternalSemaphore_t renderDone_{nullptr};
    oroExternalSemaphore_t readDone_{nullptr};
    bool launched_{false};  // a pipelined launch is outstanding (stop_ not yet waited)
    double lastGpuTimeMs_{0.0};
    [[nodiscard]] std::expected<void, core::Error> waitLaunched();
    void destroyImports() noexcept;
};

std::expected<void, core::Error>
HiprtRenderer::attachSharedFrame(std::span<const SharedFrameHandle> slots) {
    detachSharedFrame();
    std::vector<SharedFrameHandle> owned{slots.begin(), slots.end()};
    const auto closeAll = [&] {
        for (SharedFrameHandle& h : owned) {
            core::closeNativeHandle(h.memory);
            core::closeNativeHandle(h.renderDone);
            core::closeNativeHandle(h.readDone);
        }
    };
    const auto fail = [&](std::string_view what, oroError_t e) {
        closeAll();
        destroyImports();
        return hipError(what, e);
    };

    for (SharedFrameHandle& h : owned) {
        ImportedSlot slot{
            .memory = nullptr, .pointer = nullptr, .bytes = h.bytes, .extent = h.extent};
        const oroExternalMemoryHandleDesc desc = externalMemoryDesc(h.memory, h.bytes);
        if (const oroError_t e = oroImportExternalMemory(&slot.memory, &desc); e != oroSuccess) {
            return fail("hipImportExternalMemory", e);
        }
        core::releaseImportedHandle(h.memory);
        oroExternalMemoryBufferDesc bufferDesc{};
        bufferDesc.offset = 0;
        bufferDesc.size = h.bytes;
        bufferDesc.flags = 0;
        if (const oroError_t e =
                oroExternalMemoryGetMappedBuffer(&slot.pointer, slot.memory, &bufferDesc);
            e != oroSuccess) {
            importedSlots_.push_back(slot);
            return fail("hipExternalMemoryGetMappedBuffer", e);
        }
        importedSlots_.push_back(slot);
    }
    if (!owned.empty() && owned.front().renderDone.valid()) {
        for (auto [handle, target, what] : {std::tuple{&owned.front().renderDone, &renderDone_,
                                                       "hipImportExternalSemaphore(renderDone)"},
                                            std::tuple{&owned.front().readDone, &readDone_,
                                                       "hipImportExternalSemaphore(readDone)"}}) {
            // The viewport exports Vulkan timeline semaphores. Try the timeline handle type
            // first, then the plain opaque type some HIP versions expect.
            const auto [timeline, opaque] = externalSemaphoreDescs(*handle);
            oroError_t e = oroImportExternalSemaphore(target, &timeline);
            if (e != oroSuccess) {
                e = oroImportExternalSemaphore(target, &opaque);
                if (e == oroSuccess) {
                    core::logInfo("HIPRT: imported {} as an opaque semaphore", what);
                }
            }
            if (e != oroSuccess) {
                return fail(what, e);
            }
            core::releaseImportedHandle(*handle);
        }
    }
    closeAll();  // whatever was not consumed (duplicates on later handles)
    return {};
}

void HiprtRenderer::destroyImports() noexcept {
    if (readDone_ != nullptr) {
        (void)oroDestroyExternalSemaphore(readDone_);
        readDone_ = nullptr;
    }
    if (renderDone_ != nullptr) {
        (void)oroDestroyExternalSemaphore(renderDone_);
        renderDone_ = nullptr;
    }
    for (ImportedSlot& slot : importedSlots_) {
        if (slot.pointer != nullptr) {
            (void)oroFree(slot.pointer);
        }
        if (slot.memory != nullptr) {
            (void)oroDestroyExternalMemory(slot.memory);
        }
    }
    importedSlots_.clear();
}

void HiprtRenderer::detachSharedFrame() {
    if (stream_ != nullptr) {
        if (auto waited = waitLaunched(); !waited) {
            core::logWarn("HIPRT: {}", waited.error().message);
        }
        (void)oroStreamSynchronize(stream_);
    }
    destroyImports();
}

std::expected<void, core::Error> HiprtRenderer::waitLaunched() {
    if (!launched_) {
        return {};
    }
    launched_ = false;
    RTX_HIP_TRY(oroEventSynchronize(stop_), "hipEventSynchronize");
    float ms = 0.0F;
    RTX_HIP_TRY(oroEventElapsedTime(&ms, start_, stop_), "hipEventElapsedTime");
    lastGpuTimeMs_ = static_cast<double>(ms);
    return {};
}

std::expected<void, core::Error> HiprtRenderer::init(std::uint32_t deviceId) {
    HipRuntime& runtime = HipRuntime::instance();
    auto devices = runtime.devices();
    if (!devices) {
        return std::unexpected(devices.error());
    }
    const auto candidates = evaluateDevices(*devices, requirements());
    const DeviceCandidate* chosen = nullptr;
    for (const DeviceCandidate& c : candidates) {
        if (c.info.id == deviceId) {
            chosen = &c;
        }
    }
    if (chosen == nullptr) {
        return core::makeError(core::ErrorCode::NoCapableDevice,
                               "HIP device " + std::to_string(deviceId) + " does not exist");
    }
    if (!chosen->selectable) {
        return core::makeError(core::ErrorCode::NoCapableDevice,
                               chosen->info.name + " cannot be used by HIPRT: " + chosen->reason);
    }
    info_ = chosen->info;

    const oroDevice rawDevice = runtime.rawDevice(deviceId);
    RTX_EXPECT_TRY(runtime.primaryContext(deviceId).transform([&](oroCtx ctx) { ctx_ = ctx; }));
    RTX_HIP_TRY(oroCtxSetCurrent(ctx_), "hipCtxSetCurrent");
    RTX_HIP_TRY(oroStreamCreate(&stream_), "hipStreamCreate");

    hiprtContextCreationInput input{};
    input.ctxt = oroGetRawCtx(ctx_);
    input.device = oroGetRawDevice(rawDevice);  // HIPRT packs the ordinal itself
    input.deviceType = hiprtDeviceAMD;
    RTX_HIPRT_TRY(hiprtCreateContext(HIPRT_API_VERSION, input, context_), "hiprtCreateContext");
    (void)hiprtSetLogLevel(context_, hiprtLogLevelError);

    // Kernel cache next to the executable (FR-007). HIPRT fails a build when it cannot write
    // its cache file, so an unwritable directory is replaced by one under the temp directory
    // with a warning (FR-010: the run still works, the build-tree cache is not reused).
    std::filesystem::path cacheDir = kernelCacheDirectory();
    if (!ensureWritableDirectory(cacheDir)) {
        const std::filesystem::path fallback =
            std::filesystem::temp_directory_path() / "rtx-viewer-hiprt-cache";
        core::logWarn("HIPRT: kernel cache directory {} is not writable; using {}",
                      cacheDir.string(), fallback.string());
        cacheDir = fallback;
        (void)ensureWritableDirectory(cacheDir);
    }
    const std::string cacheDirText = cacheDir.string();
    RTX_HIPRT_TRY(hiprtSetCacheDirPath(context_, cacheDirText.c_str()), "hiprtSetCacheDirPath");

    RTX_HIP_TRY(oroEventCreate(&start_), "hipEventCreate");
    RTX_HIP_TRY(oroEventCreate(&stop_), "hipEventCreate");

    // Traversal stack: the private 64-entry stack overflows on deep BVHs (1M-triangle meshes);
    // a dynamic global stack is sized by HIPRT for the active threads of the device.
    hiprtGlobalStackBufferInput stackInput{};
    stackInput.type = hiprtStackTypeDynamic;
    stackInput.entryType = hiprtStackEntryTypeInteger;
    stackInput.stackSize = kStackSize;
    stackInput.threadCount = 0;
    RTX_HIPRT_TRY(hiprtCreateGlobalStackBuffer(context_, stackInput, stack_),
                  "hiprtCreateGlobalStackBuffer");
    stackCreated_ = true;
    RTX_EXPECT_TRY(params_.allocate(sizeof(FrameParams), "hipMalloc(params)"));

    return buildKernel();  // an empty scene needs no top level
}

std::expected<void, core::Error> HiprtRenderer::buildKernel() {
    const bool warm = kernelCacheWarm();
    core::logInfo("HIPRT: {}",
                  warm ? "loading kernels from the cache…" : "compiling kernels (cache cold)…");
    const auto started = std::chrono::steady_clock::now();

    std::array<const char*, 1> functionNames = {kKernelName};
    hiprtApiFunction function = nullptr;
    hiprtApiModule module = nullptr;
    // No compiler options (no fast-math: image parity with the Vulkan shaders), no custom
    // geometry / ray types.
    const std::string source{kNormalsKernelSource};
    RTX_HIPRT_TRY(hiprtBuildTraceKernels(context_, 1, functionNames.data(), source.c_str(),
                                         kModuleName, 0, nullptr, nullptr, 0, nullptr, 0, 0,
                                         nullptr, &function, &module, true),
                  "hiprtBuildTraceKernels");
    function_ = static_cast<oroFunction>(function);
    module_ = static_cast<oroModule>(module);

    const double seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    core::logInfo("HIPRT: kernels {} in {:.2f} s", warm ? "loaded from cache" : "compiled",
                  seconds);
    return {};
}

std::expected<void, core::Error>
HiprtRenderer::addMesh(scene::MeshId id, std::shared_ptr<const scene::Mesh> geometry) {
    RTX_EXPECT_TRY(waitLaunched());  // the only user of the geometries and the scene
    HiprtMesh mesh;
    mesh.id = id;
    mesh.vertexCount = static_cast<std::uint32_t>(geometry->positions.size());
    mesh.triangleCount = static_cast<std::uint32_t>(geometry->triangleCount());
    RTX_EXPECT_TRY(mesh.positions.allocate(geometry->positions.size() * sizeof(glm::vec3),
                                           "hipMalloc(positions)"));
    RTX_EXPECT_TRY(mesh.positions.upload(geometry->positions.data(), mesh.positions.size(),
                                         "hipMemcpyHtoD(positions)"));
    RTX_EXPECT_TRY(mesh.indices.allocate(geometry->indices.size() * sizeof(std::uint32_t),
                                         "hipMalloc(indices)"));
    RTX_EXPECT_TRY(mesh.indices.upload(geometry->indices.data(), mesh.indices.size(),
                                       "hipMemcpyHtoD(indices)"));

    hiprtTriangleMeshPrimitive triangles{};
    triangles.vertices = mesh.positions.get();
    triangles.vertexCount = mesh.vertexCount;
    triangles.vertexStride = sizeof(glm::vec3);
    triangles.triangleIndices = mesh.indices.get();
    triangles.triangleCount = mesh.triangleCount;
    triangles.triangleStride = 3 * sizeof(std::uint32_t);
    hiprtGeometryBuildInput input{};
    input.type = hiprtPrimitiveTypeTriangleMesh;
    input.primitive.triangleMesh = triangles;

    const hiprtBuildOptions options = highQualityBuild();
    std::size_t tempSize = 0;
    RTX_HIPRT_TRY(hiprtGetGeometryBuildTemporaryBufferSize(context_, input, options, tempSize),
                  "hiprtGetGeometryBuildTemporaryBufferSize");
    DeviceBuffer temp;
    RTX_EXPECT_TRY(temp.allocate(tempSize, "hipMalloc(geometry temp)"));
    RTX_HIPRT_TRY(hiprtCreateGeometry(context_, input, options, mesh.geometry),
                  "hiprtCreateGeometry");
    if (const ::hiprtError e = hiprtBuildGeometry(context_, hiprtBuildOperationBuild, input,
                                                  options, temp.get(), stream_, mesh.geometry);
        e != hiprtSuccess) {
        destroyMesh(mesh);
        return hiprtError("hiprtBuildGeometry", e);
    }
    RTX_HIP_TRY(oroStreamSynchronize(stream_), "hipStreamSynchronize");

    meshes_.push_back(std::move(mesh));
    return {};
}

const HiprtMesh* HiprtRenderer::findMesh(scene::MeshId id) const {
    const auto found = std::ranges::find(meshes_, id, &HiprtMesh::id);
    return found == meshes_.end() ? nullptr : &*found;
}

std::expected<void, core::Error> HiprtRenderer::removeMesh(scene::MeshId id) {
    RTX_EXPECT_TRY(waitLaunched());
    const auto found = std::ranges::find(meshes_, id, &HiprtMesh::id);
    if (found == meshes_.end()) {
        return core::makeError(core::ErrorCode::NotFound,
                               "the renderer has no mesh #" + std::to_string(id.value));
    }
    std::vector<MeshInstance> rest = instances_;
    if (std::erase_if(rest, [&](const MeshInstance& i) { return i.mesh == id; }) > 0) {
        RTX_EXPECT_TRY(replaceInstances(std::move(rest)));
    }
    destroyMesh(*found);
    meshes_.erase(found);
    return {};
}

std::expected<void, core::Error>
HiprtRenderer::addInstances(std::span<const MeshInstance> instances) {
    RTX_EXPECT_TRY(waitLaunched());
    std::vector<MeshInstance> all = instances_;
    all.insert(all.end(), instances.begin(), instances.end());
    std::ranges::sort(all, {}, &MeshInstance::id);
    return replaceInstances(std::move(all));
}

std::expected<void, core::Error>
HiprtRenderer::setInstances(std::span<const MeshInstance> instances) {
    RTX_EXPECT_TRY(waitLaunched());
    std::vector<MeshInstance> all{instances.begin(), instances.end()};
    std::ranges::sort(all, {}, &MeshInstance::id);
    return replaceInstances(std::move(all));
}

std::expected<void, core::Error> HiprtRenderer::removeInstance(scene::InstanceId id) {
    RTX_EXPECT_TRY(waitLaunched());
    std::vector<MeshInstance> rest = instances_;
    if (std::erase_if(rest, [&](const MeshInstance& i) { return i.id == id; }) == 0) {
        return core::makeError(core::ErrorCode::NotFound,
                               "the renderer has no instance #" + std::to_string(id.value));
    }
    return replaceInstances(std::move(rest));
}

std::expected<void, core::Error> HiprtRenderer::setPlacement(scene::InstanceId id,
                                                             const glm::mat4& placement) {
    RTX_EXPECT_TRY(waitLaunched());
    const auto found = std::ranges::find(instances_, id, &MeshInstance::id);
    if (found == instances_.end()) {
        return core::makeError(core::ErrorCode::NotFound,
                               "the renderer has no instance #" + std::to_string(id.value));
    }
    const auto build = [&](const glm::mat4& matrix) -> std::expected<void, core::Error> {
        const hiprtFrameMatrix frame = toFrame(matrix);
        const auto offset =
            static_cast<std::size_t>(found - instances_.begin()) * sizeof(hiprtFrameMatrix);
        RTX_EXPECT_TRY(top_.frames.upload(&frame, sizeof(frame), "hipMemcpyHtoD(frame)", offset));
        return buildScene(top_, instances_.size());
    };
    if (auto built = build(placement); !built) {
        std::ignore =
            build(found->placement);  // the previous placement; the first error is reported
        return built;
    }
    found->placement = placement;
    return {};
}

std::expected<void, core::Error>
HiprtRenderer::createTopLevel(TopLevel& top, std::span<const MeshInstance> instances) const {
    const auto count = static_cast<std::uint32_t>(instances.size());
    if (count == 0) {
        return {};  // an empty scene: the kernel sees scene == nullptr and misses everything
    }
    // One table entry per instance: the kernel only gets the number of the instance. Instances of
    // the same mesh have the same pointers.
    std::vector<hiprtInstance> entries(count);
    std::vector<hiprtFrameMatrix> frames(count);
    std::vector<ObjectGeometry> table(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const HiprtMesh* mesh = findMesh(instances[i].mesh);
        if (mesh == nullptr) {
            return core::makeError(core::ErrorCode::NotFound,
                                   "the renderer has no mesh #" +
                                       std::to_string(instances[i].mesh.value));
        }
        entries[i].type = hiprtInstanceTypeGeometry;
        entries[i].geometry = mesh->geometry;
        frames[i] = toFrame(instances[i].placement);
        table[i] =
            ObjectGeometry{.positions = static_cast<const float*>(mesh->positions.get()),
                           .indices = static_cast<const std::uint32_t*>(mesh->indices.get())};
    }
    RTX_EXPECT_TRY(top.instances.allocate(count * sizeof(hiprtInstance), "hipMalloc(instances)"));
    RTX_EXPECT_TRY(
        top.instances.upload(entries.data(), top.instances.size(), "hipMemcpyHtoD(instances)"));
    RTX_EXPECT_TRY(top.frames.allocate(count * sizeof(hiprtFrameMatrix), "hipMalloc(frames)"));
    RTX_EXPECT_TRY(top.frames.upload(frames.data(), top.frames.size(), "hipMemcpyHtoD(frames)"));
    RTX_EXPECT_TRY(top.objectTable.allocate(count * sizeof(ObjectGeometry), "hipMalloc(objects)"));
    RTX_EXPECT_TRY(
        top.objectTable.upload(table.data(), top.objectTable.size(), "hipMemcpyHtoD(objects)"));

    const hiprtSceneBuildInput input = sceneInput(top, count);
    const hiprtBuildOptions options = highQualityBuild();
    std::size_t tempSize = 0;
    RTX_HIPRT_TRY(hiprtGetSceneBuildTemporaryBufferSize(context_, input, options, tempSize),
                  "hiprtGetSceneBuildTemporaryBufferSize");
    RTX_EXPECT_TRY(top.temp.allocate(tempSize, "hipMalloc(scene temp)"));
    RTX_HIPRT_TRY(hiprtCreateScene(context_, input, options, top.scene), "hiprtCreateScene");
    return buildScene(top, count);
}

std::expected<void, core::Error> HiprtRenderer::buildScene(const TopLevel& top,
                                                           std::size_t instanceCount) const {
    const hiprtSceneBuildInput input = sceneInput(top, static_cast<std::uint32_t>(instanceCount));
    RTX_HIPRT_TRY(hiprtBuildScene(context_, hiprtBuildOperationBuild, input, highQualityBuild(),
                                  top.temp.get(), stream_, top.scene),
                  "hiprtBuildScene");
    RTX_HIP_TRY(oroStreamSynchronize(stream_), "hipStreamSynchronize");
    return {};
}

std::expected<void, core::Error>
HiprtRenderer::replaceInstances(std::vector<MeshInstance> instances) {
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

std::expected<void, core::Error> HiprtRenderer::ensureExtent(Extent2D extent) {
    if (extent == extent_ && output_.get() != nullptr) {
        return {};
    }
    RTX_EXPECT_TRY(output_.allocate(extent.pixelCount() * sizeof(glm::vec4), "hipMalloc(output)"));
    host_.resize(extent.pixelCount());
    extent_ = extent;
    return {};
}

std::expected<RenderResult, core::Error>
HiprtRenderer::render(const CameraData& camera, Extent2D extent, const FrameSync* sync) {
    if (extent.width == 0 || extent.height == 0) {
        return core::makeError(core::ErrorCode::Hip, "render: empty extent");
    }
    RTX_EXPECT_TRY(waitLaunched());  // a pipelined launch completes first

    const bool onGpu = sync != nullptr;
    void* output = nullptr;
    if (onGpu) {
        if (sync->slot >= importedSlots_.size()) {
            return core::makeError(core::ErrorCode::Interop, "render: no shared frame attached");
        }
        if (importedSlots_[sync->slot].extent != extent) {
            return core::makeError(core::ErrorCode::Interop, "render: shared frame size mismatch");
        }
        if (sync->gpuSync && (renderDone_ == nullptr || readDone_ == nullptr)) {
            return core::makeError(core::ErrorCode::Interop, "render: no shared semaphores");
        }
        output = importedSlots_[sync->slot].pointer;
    } else {
        RTX_EXPECT_TRY(ensureExtent(extent));
        output = output_.get();
    }

    const FrameParams params{
        .viewInverse = camera.viewInverse,
        .projInverse = camera.projInverse,
        .scene = top_.scene,
        .output = output,
        .objects = static_cast<const ObjectGeometry*>(top_.objectTable.get()),
        .width = extent.width,
        .height = extent.height,
        .background = kBackground,
        .stack = stack_,
    };
    RTX_EXPECT_TRY(params_.upload(&params, sizeof(params), "hipMemcpyHtoD(params)"));

    if (onGpu && sync->gpuSync) {
        // Wait for the viewport's read of this slot's previous frame (outside the measurement).
        const std::uint64_t previous = sync->frameNumber >= importedSlots_.size()
                                           ? sync->frameNumber - importedSlots_.size()
                                           : 0;
        oroExternalSemaphoreWaitParams waitParams{};
        waitParams.params.fence.value = previous;
        RTX_HIP_TRY(oroWaitExternalSemaphoresAsync(&readDone_, &waitParams, 1, stream_),
                    "hipWaitExternalSemaphoresAsync(readDone)");
    }

    // Measured scope: the kernel launch only (constitution, Principle IV).
    void* paramsPtr = params_.get();
    const std::array<const void*, 1> args = {static_cast<const void*>(&paramsPtr)};
    const std::uint32_t gridX = (extent.width + kBlockSize - 1) / kBlockSize;
    const std::uint32_t gridY = (extent.height + kBlockSize - 1) / kBlockSize;
    RTX_HIP_TRY(oroEventRecord(start_, stream_), "hipEventRecord");
    RTX_HIP_TRY(oroModuleLaunchKernel(function_, gridX, gridY, 1, kBlockSize, kBlockSize, 1, 0,
                                      stream_, args.data(), nullptr),
                "hipModuleLaunchKernel");
    RTX_HIP_TRY(oroEventRecord(stop_, stream_), "hipEventRecord");
    launched_ = true;

    if (onGpu && sync->gpuSync) {
        oroExternalSemaphoreSignalParams signalParams{};
        signalParams.params.fence.value = sync->frameNumber;
        RTX_HIP_TRY(oroSignalExternalSemaphoresAsync(&renderDone_, &signalParams, 1, stream_),
                    "hipSignalExternalSemaphoresAsync(renderDone)");
    }
    if (onGpu && sync->pipelined) {
        return RenderResult{.frame = FrameView{.extent = extent, .pixels = {}},
                            .gpuTimeMs = lastGpuTimeMs_,
                            .onGpu = true,
                            .slot = sync->slot,
                            .frameNumber = sync->frameNumber};
    }
    RTX_EXPECT_TRY(waitLaunched());
    if (onGpu) {
        return RenderResult{.frame = FrameView{.extent = extent, .pixels = {}},
                            .gpuTimeMs = lastGpuTimeMs_,
                            .onGpu = true,
                            .slot = sync->slot,
                            .frameNumber = sync->frameNumber};
    }

    RTX_HIP_TRY(oroMemcpyDtoH(host_.data(), output_.get(), host_.size() * sizeof(glm::vec4)),
                "hipMemcpyDtoH");
    return RenderResult{.frame = FrameView{.extent = extent_, .pixels = host_},
                        .gpuTimeMs = lastGpuTimeMs_,
                        .onGpu = false,
                        .slot = 0,
                        .frameNumber = 0};
}

void HiprtRenderer::destroyTopLevel(TopLevel& top) const noexcept {
    if (top.scene != nullptr) {
        (void)hiprtDestroyScene(context_, top.scene);
        top.scene = nullptr;
    }
    top.instances.free();
    top.frames.free();
    top.objectTable.free();
    top.temp.free();
}

void HiprtRenderer::destroyMesh(HiprtMesh& mesh) noexcept {
    if (mesh.geometry != nullptr) {
        (void)hiprtDestroyGeometry(context_, mesh.geometry);
        mesh.geometry = nullptr;
    }
    mesh.positions.free();
    mesh.indices.free();
}

void HiprtRenderer::shutdown() noexcept {
    if (stream_ != nullptr) {
        std::ignore = waitLaunched();  // shutting down: nothing to report
        (void)oroStreamSynchronize(stream_);
    }
    destroyImports();
    if (context_ != nullptr) {
        destroyTopLevel(top_);
        for (HiprtMesh& mesh : meshes_) {
            destroyMesh(mesh);
        }
        meshes_.clear();
        instances_.clear();
    }
    output_.free();
    params_.free();
    if (stackCreated_) {
        (void)hiprtDestroyGlobalStackBuffer(context_, stack_);
        stackCreated_ = false;
    }
    if (stop_ != nullptr) {
        (void)oroEventDestroy(stop_);
        stop_ = nullptr;
    }
    if (start_ != nullptr) {
        (void)oroEventDestroy(start_);
        start_ = nullptr;
    }
    // The trace module belongs to HIPRT's module cache and is unloaded with the context.
    module_ = nullptr;
    function_ = nullptr;
    if (context_ != nullptr) {
        (void)hiprtDestroyContext(context_);
        context_ = nullptr;
    }
    if (stream_ != nullptr) {
        (void)oroStreamDestroy(stream_);
        stream_ = nullptr;
    }
    ctx_ = nullptr;  // the primary context belongs to HipRuntime
}

}  // namespace

BackendRequirements requirements() {
    return backendDescriptor(BackendId::Hiprt).requirements;
}

std::expected<std::vector<DeviceInfo>, core::Error> enumerateHipDevices() {
    auto devices = HipRuntime::instance().devices();
    if (!devices) {
        return std::unexpected(devices.error());
    }
    return std::vector<DeviceInfo>{devices->begin(), devices->end()};
}

std::filesystem::path kernelCacheDirectory() {
    return core::executableDirectory() / "hiprt_cache";  // relative when the directory is unknown
}

bool kernelCacheWarm() {
    std::error_code ec;
    const auto dir = kernelCacheDirectory();
    if (!std::filesystem::is_directory(dir, ec)) {
        return false;
    }
    for (const auto& entry : std::filesystem::directory_iterator{dir, ec}) {
        if (entry.is_regular_file(ec)) {
            return true;
        }
    }
    return false;
}

std::expected<std::unique_ptr<Renderer>, core::Error> createHiprtRenderer(std::uint32_t deviceId) {
    auto renderer = std::make_unique<HiprtRenderer>();
    if (auto initialized = renderer->init(deviceId); !initialized) {
        return std::unexpected(initialized.error());
    }
    return renderer;
}

}  // namespace rtx::render::hiprt
