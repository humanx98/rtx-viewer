#include "app/application.hpp"

#include "core/log.hpp"
#include "render/device_selection.hpp"
#include "render/vulkan_rt/vulkan_rt_renderer.hpp"
#include "scene/bounds.hpp"
#include "viewport/vulkan/vulkan_viewport.hpp"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace rtx::app {

namespace {

void glfwErrorCallback(int code, const char* description) {
    core::logError("[glfw] {}: {}", code, description != nullptr ? description : "");
}

constexpr float kDefaultAspect = 16.0F / 9.0F;

}  // namespace

Application::~Application() {
    // Reverse creation order: renderer and viewport before the instance, GLFW last.
    load_.reset();
    renderer_.reset();
    viewport_.reset();
    instance_.reset();
    if (dialogsInitialized_) {
        shutdownDialogs();
    }
    if (glfwInitialized_) {
        glfwTerminate();
    }
}

float Application::aspectRatio() const noexcept {
    if (viewportSize_.x == 0 || viewportSize_.y == 0) {
        return kDefaultAspect;
    }
    return static_cast<float>(viewportSize_.x) / static_cast<float>(viewportSize_.y);
}

bool Application::initialize() {
    glfwSetErrorCallback(&glfwErrorCallback);
    if (glfwInit() != GLFW_TRUE) {
        core::logError("glfwInit failed");
        return false;
    }
    glfwInitialized_ = true;
    if (glfwVulkanSupported() != GLFW_TRUE) {
        core::logError("GLFW: Vulkan is not supported on this system");
        return false;
    }

    std::uint32_t extensionCount = 0;
    const char** extensions = glfwGetRequiredInstanceExtensions(&extensionCount);
    if (extensions == nullptr) {
        core::logError("GLFW could not report the required Vulkan instance extensions");
        return false;
    }
    auto instance = render::vulkan_common::VulkanInstance::create(
        std::span<const char* const>{extensions, extensionCount});
    if (!instance) {
        core::logError("Vulkan instance: {}", instance.error().message);
        return false;
    }
    instance_ = std::move(*instance);

    // Device policy: first selectable discrete GPU (constitution, Principle VI).
    const auto devices = instance_->devices();
    for (const auto& d : devices) {
        core::logInfo("Device {}: {} (api {}.{})", d.id, d.name,
                      render::apiVersionMajor(d.apiVersion), render::apiVersionMinor(d.apiVersion));
    }
    const auto candidates = render::evaluateDevices(devices, render::vulkan_rt::requirements());
    std::optional<std::uint32_t> renderDeviceId;
    if (auto picked = render::pickDefaultDevice(candidates); picked) {
        auto renderer = render::vulkan_rt::createVulkanRtRenderer(*instance_, picked->id);
        if (renderer) {
            renderer_ = std::move(*renderer);
            renderDeviceId = picked->id;
        } else {
            core::logError("Renderer: {}", renderer.error().message);
            noDeviceMessage_ =
                std::format("Ray traced rendering is not available: {}", renderer.error().message);
            state_ = State::NoDevice;
        }
    } else {
        core::logWarn("No capable GPU: {}", picked.error().message);
        noDeviceMessage_ =
            std::format("Ray traced rendering is not available: {}", picked.error().message);
        state_ = State::NoDevice;
    }

    auto viewport = viewport::createVulkanViewport(*instance_, renderDeviceId);
    if (!viewport) {
        core::logError("Viewport: {}", viewport.error().message);
        return false;
    }
    viewport_ = std::move(*viewport);

    if (auto dialogs = initDialogs(); !dialogs) {
        core::logWarn("{}", dialogs.error().message);
    } else {
        dialogsInitialized_ = true;
    }

    camera_.reset(kDefaultAspect);
    lastTime_ = glfwGetTime();
    return true;
}

int Application::run(std::span<const std::filesystem::path> objPaths) {
    if (!initialize()) {
        return 1;
    }
    pendingPaths_.assign(objPaths.begin(), objPaths.end());
    if (const char* dump = std::getenv("RTX_VIEWER_DUMP_FRAME"); dump != nullptr && *dump != 0) {
        dumpPath_ = std::filesystem::path{dump};
        if (const char* exitAfter = std::getenv("RTX_VIEWER_EXIT_AFTER_DUMP");
            exitAfter != nullptr && std::string_view{exitAfter} == "1") {
            exitAfterDump_ = true;
        }
    }

    while (viewport_->isOpen()) {
        if (!viewport_->beginFrame()) {
            continue;
        }
        const double now = glfwGetTime();
        const float dt = static_cast<float>(std::clamp(now - lastTime_, 0.0, 0.25));
        lastTime_ = now;

        frame(dt);

        if (auto r = viewport_->endFrame(); !r) {
            core::logError("Present failed: {}", r.error().message);
            return 1;
        }
    }
    return 0;
}

ui::UiState Application::uiState() const {
    ui::UiState state;
    state.backendName = renderer_ ? renderer_->name() : std::string_view{"Vulkan RT pipeline"};
    state.gpuName = renderer_ ? std::string_view{renderer_->device().name} : "none";
    state.objectCount = scene_.size();
    if (state_ == State::Loading && load_ != nullptr) {
        state.loadingFileName = load_->fileName();
    }
    if (state_ == State::NoDevice) {
        state.noDeviceMessage = noDeviceMessage_;
    }
    state.openEnabled = state_ != State::Loading;
    return state;
}

void Application::frame(float dtSeconds) {
    pollLoad();

    ui::UiState state = uiState();
    state.stats = stats_.snapshot();
    const ui::UiActions actions =
        mainWindow_.draw(state, messages_, [&] { viewport_->drawFrame(); });
    viewportSize_ = actions.viewportContentSize;

    if (actions.quitRequested) {
        viewport_->requestClose();
    }
    if (actions.openRequested && state_ != State::Loading) {
        beginLoad();
    }
    if (state_ != State::Loading && !pendingPaths_.empty()) {
        startLoad(std::move(pendingPaths_.front()));
        pendingPaths_.pop_front();
    }
    if (state_ == State::Idle) {
        renderScene(actions, dtSeconds);
    }
}

void Application::startLoad(std::filesystem::path path) {
    load_ = std::make_unique<ModelLoad>(std::move(path), loader_);
    state_ = State::Loading;
    core::logInfo("Loading {}", load_->path().string());
}

void Application::dumpFrame(const std::filesystem::path& path, const render::FrameView& frame) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        core::logError("Cannot write frame dump {}", path.string());
        return;
    }
    out << "P6\n" << frame.extent.width << ' ' << frame.extent.height << "\n255\n";
    std::vector<unsigned char> row(static_cast<std::size_t>(frame.extent.width) * 3);
    for (std::uint32_t y = 0; y < frame.extent.height; ++y) {
        for (std::uint32_t x = 0; x < frame.extent.width; ++x) {
            const glm::vec4& p =
                frame.pixels[(static_cast<std::size_t>(y) * frame.extent.width) + x];
            for (int c = 0; c < 3; ++c) {
                row[(static_cast<std::size_t>(x) * 3) + static_cast<std::size_t>(c)] =
                    static_cast<unsigned char>(std::lround(std::clamp(p[c], 0.0F, 1.0F) * 255.0F));
            }
        }
        out.write(reinterpret_cast<const char*>(row.data()),
                  static_cast<std::streamsize>(row.size()));
    }
    core::logInfo("Frame dump written to {} ({}x{})", path.string(), frame.extent.width,
                  frame.extent.height);
}

void Application::beginLoad() {
    auto chosen = openObjDialog();
    if (!chosen) {
        messages_.add(chosen.error().message);
        return;
    }
    if (!chosen->has_value()) {
        return;  // cancelled: nothing changes
    }
    startLoad(std::move(**chosen));
}

void Application::pollLoad() {
    if (state_ != State::Loading || load_ == nullptr || !load_->ready()) {
        return;
    }
    const std::string fileName = load_->fileName();
    auto mesh = load_->take();
    load_.reset();
    state_ = renderer_ ? State::Idle : State::NoDevice;

    if (!mesh) {
        messages_.add(std::format("Failed to load {}: {}", fileName, mesh.error().message));
        return;
    }

    // GPU upload first (with the id the scene will assign), then the scene: a GPU failure
    // leaves the scene unchanged.
    if (renderer_) {
        const auto placement = scene::normalizationMatrix(scene::computeAabb(**mesh));
        if (auto r = renderer_->addObject(scene_.nextId(), *mesh, placement); !r) {
            messages_.add(std::format("Failed to load {}: {}", fileName, r.error().message));
            return;
        }
    }
    const auto& object = scene_.add(fileName, *mesh);
    core::logInfo("Loaded {}: {} vertices, {} triangles (object {})", fileName,
                  object.mesh->positions.size(), object.mesh->triangleCount(), object.id.value);
    camera_.reset(aspectRatio());
}

void Application::renderScene(const ui::UiActions& actions, float dtSeconds) {
    if (!renderer_) {
        return;
    }
    scene::CameraController::update(camera_, actions.cameraInput, dtSeconds);

    const render::Extent2D extent{.width = actions.viewportContentSize.x,
                                  .height = actions.viewportContentSize.y};
    if (extent.pixelCount() == 0) {
        return;  // collapsed / hidden panel: rendering pauses
    }

    auto result = renderer_->render(render::makeCameraData(camera_, aspectRatio()), extent);
    if (!result) {
        messages_.add(std::format("Render failed: {}", result.error().message));
        return;
    }
    if (auto upload = viewport_->uploadFrame(result->frame); !upload) {
        messages_.add(std::format("Frame upload failed: {}", upload.error().message));
        return;
    }
    stats_.addGpuSample(result->gpuTimeMs);
    stats_.addFrameTick();

    if (dumpPath_ && pendingPaths_.empty()) {
        dumpFrame(*dumpPath_, result->frame);
        core::logInfo("GPU trace time of the dumped frame: {:.3f} ms", result->gpuTimeMs);
        dumpPath_.reset();
        if (exitAfterDump_) {
            viewport_->requestClose();
        }
    }
}

}  // namespace rtx::app
