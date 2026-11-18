#pragma once

#include "app/model_loading.hpp"
#include "render/backend_registry.hpp"
#include "render/render_stats.hpp"
#include "render/renderer.hpp"
#include "render/vulkan_common/vulkan_instance.hpp"
#include "scene/camera.hpp"
#include "scene/obj_mesh_loader.hpp"
#include "scene/scene.hpp"
#include "ui/main_window.hpp"
#include "ui/messages.hpp"
#include "viewport/viewport.hpp"

#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace rtx::app {

// Main loop and state machine (Idle / Loading / Switching / NoDevice); wires scene, camera,
// renderer, viewport and UI together. See specs/002-vulkan-ray-query-backend/data-model.md.
class Application {
public:
    Application() = default;
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;
    Application(Application&&) = delete;
    Application& operator=(Application&&) = delete;
    ~Application();

    // `objPaths`: OBJ files to load at startup, in order (same path as File -> Open).
    // `requestedBackend`: preferred startup backend (cli id), from --backend or the
    // RTX_VIEWER_BACKEND environment variable. Returns the process exit code.
    int run(std::span<const std::filesystem::path> objPaths,
            const std::optional<std::string>& requestedBackend);

private:
    enum class State : std::uint8_t { Idle, Loading, Switching, NoDevice };

    [[nodiscard]] bool initialize(const std::optional<std::string>& requestedBackend);
    void frame(float dtSeconds);
    void beginLoad();
    void startLoad(std::filesystem::path path);
    void pollLoad();
    void performSwitch();
    [[nodiscard]] std::expected<void, core::Error> buildRenderer(render::BackendId backend);
    static void dumpFrame(const std::filesystem::path& path, const render::FrameView& frame);
    void renderScene(const ui::UiActions& actions, float dtSeconds);
    [[nodiscard]] ui::UiState uiState() const;
    [[nodiscard]] float aspectRatio() const noexcept;

    bool glfwInitialized_{false};
    bool dialogsInitialized_{false};
    std::unique_ptr<render::vulkan_common::VulkanInstance> instance_;
    std::unique_ptr<render::Renderer> renderer_;
    std::unique_ptr<viewport::Viewport> viewport_;

    scene::Scene scene_;
    scene::OrbitCamera camera_;
    scene::ObjMeshLoader loader_;
    render::RollingStats stats_;
    ui::MessageLog messages_;
    ui::MainWindow mainWindow_;

    State state_{State::Idle};
    std::string noDeviceMessage_;
    std::unique_ptr<ModelLoad> load_;
    std::deque<std::filesystem::path> pendingPaths_;  // command-line models not loaded yet
    glm::uvec2 viewportSize_{0};
    double lastTime_{0.0};

    // Backends: the device chosen at startup never changes in this feature.
    std::uint32_t deviceId_{0};
    std::optional<render::BackendId> activeBackend_;
    std::vector<render::BackendAvailability> backends_;
    std::optional<render::BackendId> pendingSwitch_;

    // Debug aid: RTX_VIEWER_DUMP_FRAME=<file.ppm> writes the first frame rendered after all
    // command-line models are loaded; RTX_VIEWER_EXIT_AFTER_DUMP=1 then closes the window.
    std::optional<std::filesystem::path> dumpPath_;
    bool exitAfterDump_{false};
    // Debug aid: RTX_VIEWER_SWITCH_TEST=<n> performs n alternating backend switches (one per
    // frame, through the same path as the selector) after the command-line models are loaded,
    // logging the duration and resident memory of each; the frame dump happens afterwards.
    int switchTestRemaining_{0};
    // Debug aid: RTX_VIEWER_LOG_STATS=1 logs every refreshed stats snapshot (backend, average
    // GPU trace time, FPS) for scripted stability checks.
    bool logStats_{false};
    render::StatsSnapshot lastLogged_;
};

}  // namespace rtx::app
