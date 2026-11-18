#include "app/application.hpp"

#include "app/backends.hpp"
#include "core/log.hpp"
#include "render/backend_registry.hpp"
#include "render/device_selection.hpp"
#include "scene/bounds.hpp"
#include "viewport/vulkan/vulkan_viewport.hpp"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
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

// Resident set size in MB (Linux /proc), for the scripted switch test; 0 when unavailable.
[[nodiscard]] long residentMemoryMb() {
    std::ifstream status("/proc/self/status");
    std::string line;
    while (std::getline(status, line)) {
        if (line.starts_with("VmRSS:")) {
            long kb = 0;
            if (std::sscanf(line.c_str() + 6, "%ld", &kb) == 1) {  // NOLINT(cert-err34-c)
                return kb / 1024;
            }
        }
    }
    return 0;
}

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

std::expected<void, core::Error> Application::buildRenderer(render::BackendId backend) {
    auto renderer = createRenderer(backend, *instance_, deviceId_);
    if (!renderer) {
        return std::unexpected(renderer.error());
    }
    for (const scene::SceneObject& object : scene_.objects()) {
        if (auto r = (*renderer)->addObject(object.id, object.mesh, object.placement); !r) {
            return std::unexpected(r.error());
        }
    }
    renderer_ = std::move(*renderer);
    return {};
}

bool Application::initialize(const std::optional<std::string>& requestedBackend) {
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

    // Device policy: first backend in list order with a selectable discrete GPU, or the
    // preferred backend when a device supports it (constitution VI; spec FR-014, FR-016a).
    const auto devices = instance_->devices();
    for (const auto& d : devices) {
        core::logInfo("Device {}: {} (api {}.{})", d.id, d.name,
                      render::apiVersionMajor(d.apiVersion), render::apiVersionMinor(d.apiVersion));
    }
    std::optional<render::BackendId> preferred;
    if (requestedBackend) {
        preferred = render::parseBackendId(*requestedBackend);
        if (!preferred) {
            core::logWarn("Unknown backend '{}'", *requestedBackend);
            messages_.add(std::format("Unknown backend '{}' (use vulkan-rt or vulkan-rq)",
                                      *requestedBackend));
        }
    }

    std::optional<std::uint32_t> renderDeviceId;
    if (auto choice = render::chooseStartupBackend(devices, preferred); choice) {
        deviceId_ = choice->device.id;
        renderDeviceId = deviceId_;
        backends_ = render::evaluateBackends(choice->device);
        if (preferred && *preferred != choice->backend) {
            const auto& wanted = backends_[static_cast<std::size_t>(*preferred)];
            messages_.add(std::format("Backend '{}' is not supported by {}: {}; using {}",
                                      wanted.backend.name, choice->device.name, wanted.reason,
                                      render::backendDescriptor(choice->backend).name));
        }
        if (auto built = buildRenderer(choice->backend); built) {
            activeBackend_ = choice->backend;
        } else {
            core::logError("Renderer: {}", built.error().message);
            noDeviceMessage_ =
                std::format("Ray traced rendering is not available: {}", built.error().message);
            state_ = State::NoDevice;
        }
    } else {
        core::logWarn("No capable GPU: {}", choice.error().message);
        noDeviceMessage_ =
            std::format("Ray traced rendering is not available: {}", choice.error().message);
        state_ = State::NoDevice;
        const auto discrete = std::ranges::find_if(devices, [](const render::DeviceInfo& d) {
            return d.type == render::DeviceType::Discrete;
        });
        if (discrete != devices.end()) {
            backends_ = render::evaluateBackends(*discrete);
        } else if (!devices.empty()) {
            backends_ = render::evaluateBackends(devices.front());
        }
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

int Application::run(std::span<const std::filesystem::path> objPaths,
                     const std::optional<std::string>& requestedBackend) {
    if (!initialize(requestedBackend)) {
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
    if (const char* switches = std::getenv("RTX_VIEWER_SWITCH_TEST"); switches != nullptr) {
        switchTestRemaining_ = std::max(0, std::atoi(switches));
    }
    if (const char* logStats = std::getenv("RTX_VIEWER_LOG_STATS");
        logStats != nullptr && std::string_view{logStats} == "1") {
        logStats_ = true;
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
    if (state_ == State::Switching && pendingSwitch_) {
        state.switchingToName = std::string{render::backendDescriptor(*pendingSwitch_).name};
    }
    state.backends = backends_;
    state.activeBackend = activeBackend_;
    state.openEnabled = state_ == State::Idle || state_ == State::NoDevice;
    return state;
}

void Application::frame(float dtSeconds) {
    // The "Switching to ..." overlay was presented on the previous frame; the rebuild may now
    // stall the window (spec clarification).
    if (state_ == State::Switching && pendingSwitch_) {
        performSwitch();
    }
    pollLoad();

    ui::UiState state = uiState();
    state.stats = stats_.snapshot();
    if (logStats_ && state.stats.valid &&
        (state.stats.avgGpuMs != lastLogged_.avgGpuMs || state.stats.fps != lastLogged_.fps)) {
        lastLogged_ = state.stats;
        core::logInfo("stats: {} avg {:.3f} ms fps {:.1f}", state.backendName, state.stats.avgGpuMs,
                      state.stats.fps);
    }
    const ui::UiActions actions =
        mainWindow_.draw(state, messages_, [&] { viewport_->drawFrame(); });
    viewportSize_ = actions.viewportContentSize;

    if (actions.quitRequested) {
        viewport_->requestClose();
    }
    if (actions.openRequested && (state_ == State::Idle || state_ == State::NoDevice)) {
        beginLoad();
    }
    std::optional<render::BackendId> requested = actions.requestedBackend;
    if (!requested && switchTestRemaining_ > 0 && state_ == State::Idle && activeBackend_ &&
        pendingPaths_.empty() && load_ == nullptr) {
        for (const render::BackendAvailability& b : backends_) {
            if (b.supported && b.backend.id != *activeBackend_) {
                requested = b.backend.id;
                break;
            }
        }
        if (requested) {
            --switchTestRemaining_;
        } else {
            switchTestRemaining_ = 0;  // nothing to switch to
        }
    }
    if (requested && state_ == State::Idle && activeBackend_ && *requested != *activeBackend_) {
        pendingSwitch_ = requested;
        state_ = State::Switching;
    }
    if ((state_ == State::Idle || state_ == State::NoDevice) && !pendingPaths_.empty()) {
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

void Application::performSwitch() {
    if (!pendingSwitch_) {
        state_ = State::Idle;
        return;
    }
    const render::BackendId target = *pendingSwitch_;
    const std::optional<render::BackendId> previous = activeBackend_;
    pendingSwitch_.reset();
    const std::string_view targetName = render::backendDescriptor(target).name;

    // Fresh statistics: no sample of the previous backend is mixed into the new average.
    stats_ = render::RollingStats{};
    renderer_.reset();

    const double start = glfwGetTime();
    if (auto built = buildRenderer(target); built) {
        activeBackend_ = target;
        state_ = State::Idle;
        core::logInfo("Backend switched to {} ({} objects re-added) in {:.3f} s, RSS {} MB",
                      targetName, scene_.size(), glfwGetTime() - start, residentMemoryMb());
        return;
    } else {  // NOLINT(readability-else-after-return): `built` is scoped to the if
        messages_.add(std::format("Failed to switch to {}: {}", targetName, built.error().message));
        core::logError("Failed to switch to {}: {}", targetName, built.error().message);
    }

    // Restore the previous backend; the scene and camera are untouched either way.
    if (previous) {
        const render::BackendId previousId = *previous;
        const std::string_view previousName = render::backendDescriptor(previousId).name;
        auto restored = buildRenderer(previousId);
        if (restored) {
            activeBackend_ = previousId;
            state_ = State::Idle;
            return;
        }
        messages_.add(
            std::format("Failed to restore {}: {}", previousName, restored.error().message));
        core::logError("Failed to restore {}: {}", previousName, restored.error().message);
    }
    activeBackend_.reset();
    noDeviceMessage_ = "Ray traced rendering is not available: backend switch failed";
    state_ = State::NoDevice;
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

    if (dumpPath_ && pendingPaths_.empty() && switchTestRemaining_ == 0) {
        dumpFrame(*dumpPath_, result->frame);
        core::logInfo("GPU trace time of the dumped frame: {:.3f} ms", result->gpuTimeMs);
        dumpPath_.reset();
        if (exitAfterDump_) {
            viewport_->requestClose();
        }
    }
}

}  // namespace rtx::app
