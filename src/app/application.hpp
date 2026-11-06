#pragma once

#include "app/model_loading.hpp"
#include "render/render_stats.hpp"
#include "render/renderer.hpp"
#include "render/vulkan_common/vulkan_instance.hpp"
#include "scene/camera.hpp"
#include "scene/obj_mesh_loader.hpp"
#include "scene/scene.hpp"
#include "ui/main_window.hpp"
#include "ui/messages.hpp"
#include "viewport/viewport.hpp"

#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>

namespace rtx::app {

// Main loop and state machine (Idle / Loading / NoDevice); wires scene, camera, renderer,
// viewport and UI together. See specs/001-vulkan-rt-obj-viewer/data-model.md.
class Application {
public:
    Application() = default;
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;
    Application(Application&&) = delete;
    Application& operator=(Application&&) = delete;
    ~Application();

    // `objPaths`: OBJ files to load at startup, in order (same path as File -> Open).
    // Returns the process exit code.
    int run(std::span<const std::filesystem::path> objPaths);

private:
    enum class State { Idle, Loading, NoDevice };

    [[nodiscard]] bool initialize();
    void frame(float dtSeconds);
    void beginLoad();
    void startLoad(std::filesystem::path path);
    void pollLoad();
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

    // Debug aid: RTX_VIEWER_DUMP_FRAME=<file.ppm> writes the first frame rendered after all
    // command-line models are loaded; RTX_VIEWER_EXIT_AFTER_DUMP=1 then closes the window.
    std::optional<std::filesystem::path> dumpPath_;
    bool exitAfterDump_{false};
};

}  // namespace rtx::app
