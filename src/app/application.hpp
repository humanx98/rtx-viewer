#pragma once

#include "app/assistant_setup.hpp"
#include "app/frame_path.hpp"
#include "app/model_loading.hpp"
#include "app/scene_setup.hpp"
#include "assistant/assistant.hpp"
#include "assistant/claude_chat.hpp"
#include "assistant/command_chat.hpp"
#include "assistant/responder.hpp"
#include "assistant/sentence_chat.hpp"
#include "language/language_setup.hpp"
#include "mcp/external_access.hpp"
#include "mcp/scene_tools.hpp"
#include "operations/scene_operations.hpp"
#include "operations/settings.hpp"
#include "operations/viewer.hpp"
#include "render/backend_registry.hpp"
#include "render/render_pause.hpp"
#include "render/render_stats.hpp"
#include "render/renderer.hpp"
#include "render/vulkan_common/vulkan_instance.hpp"
#include "scene/camera.hpp"
#include "scene/obj_mesh_loader.hpp"
#include "scene/scene.hpp"
#include "scene/scene_editor.hpp"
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
#include <string_view>
#include <vector>

namespace rtx::app {

// Startup options from the command line / environment (contracts/cli.md of feature 003).
struct StartupOptions {
    std::optional<std::string> backend;      // --backend / RTX_VIEWER_BACKEND (cli id)
    std::optional<std::string> gpu;          // --gpu / RTX_VIEWER_GPU (name substring)
    std::optional<std::string> viewportGpu;  // --viewport-gpu / RTX_VIEWER_VIEWPORT_GPU
    render::FramePathOptions framePath;      // --frame-path / --frame-sync / --frames-in-flight
};

// Main loop and state machine (Idle / Loading / Switching / NoDevice); wires scene, camera,
// renderer, viewport and UI together. See specs/002-vulkan-ray-query-backend/data-model.md.
class Application {
public:
    Application();
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;
    Application(Application&&) = delete;
    Application& operator=(Application&&) = delete;
    ~Application();

    // `objPaths`: OBJ files to load at startup, in order (same path as File -> Open).
    // Returns the process exit code.
    int run(std::span<const std::filesystem::path> objPaths, const StartupOptions& options);

private:
    enum class State : std::uint8_t { Idle, Loading, Switching, RebuildingViewport, NoDevice };

    [[nodiscard]] bool initialize(const StartupOptions& options);
    // Resolves a --gpu / --viewport-gpu value against `candidates` (contracts/cli.md); adds a
    // message and returns nullopt when it does not name exactly one selectable device.
    void addStartupMessage(std::string text);  // UI message log + warning in the log
    [[nodiscard]] std::optional<std::uint32_t>
    resolveDeviceOption(std::span<const render::DeviceCandidate> candidates,
                        const std::string& text, std::string_view useVerb);
    void frame(float dtSeconds);
    // What the user has clicked or pressed.
    void carryOut(const ui::UiActions& actions);
    // Scripted switches of backend and viewport GPU, one at a time.
    void runSwitchTests();
    // Connects the chat with the operations on the scene.
    void setUpOperations();
    // Lets everybody who answers in the chat go on.
    void updateAssistants();
    // The scene from the camera of the user as a picture, also while paused or minimised.
    [[nodiscard]] std::expected<mcp::ToolResult, core::Error> takeSnapshot();
    // PNG of the scene from the camera of the user, traced for it. Not part of the statistics.
    [[nodiscard]] std::expected<std::string, core::Error> tracePicture(render::Extent2D extent);
    // Runs waiting scene operations when nothing else is loading or switching.
    void updateOperations();
    // Command-line models are loaded and scripted commands are done.
    [[nodiscard]] bool scriptedSceneReady() const;
    // While paused: waits for window events, so that an unchanged window is not redrawn all the
    // time.
    void waitWhilePaused();
    void setPaused(bool paused);
    void beginLoad();
    // Who asked for a model decides what happens when it is loaded.
    enum class LoadPurpose : std::uint8_t { CommandLine, FileOpen, Operation };
    // Models of the command line are where the user starts, so they are not undone.
    [[nodiscard]] static scene::Undoable undoableFor(LoadPurpose purpose) noexcept {
        return purpose == LoadPurpose::CommandLine ? scene::Undoable::No : scene::Undoable::Yes;
    }
    // Loads a file, or adds an instance when it is loaded already.
    void openModel(std::filesystem::path path, LoadPurpose purpose);
    void startLoad(std::filesystem::path path, LoadPurpose purpose);
    // Opening a file changes scene and camera; this is one step for undo.
    void beginOpening(const std::string& name, LoadPurpose purpose);
    void resetCamera(LoadPurpose purpose);
    void pollLoad();
    void performSwitch();
    // The error: the wanted renderer could not be created; another one runs, or none.
    [[nodiscard]] std::expected<void, core::Error> switchRenderer();
    void performViewportRebuild();
    [[nodiscard]] std::expected<void, core::Error> rebuildViewport();
    // Re-runs the frame-path self-checks and decision for the current renderer / viewport pair.
    void refreshFramePath();
    // Paused with two frames in flight: shows the frame that was traced last.
    void presentPendingFrame();
    [[nodiscard]] bool renderOnGpuPath(const render::CameraData& camera, render::Extent2D extent);
    struct SwitchRequest {
        render::BackendId backend;
        std::uint32_t deviceId;
    };
    [[nodiscard]] std::expected<void, core::Error> buildRenderer(render::BackendId backend,
                                                                 std::uint32_t deviceId);
    void refreshRendererDevices(render::BackendId backend);
    [[nodiscard]] std::span<const render::DeviceInfo>
    devicesFor(render::BackendId backend) const noexcept;
    [[nodiscard]] const render::DeviceInfo* currentRendererDevice() const noexcept;
    void requestSwitch(SwitchRequest request);
    void requestViewportDevice(std::uint32_t deviceId);
    static void dumpFrame(const std::filesystem::path& path, const render::FrameView& frame);
    void renderScene(const ui::UiActions& actions, float dtSeconds);
    [[nodiscard]] ui::UiState uiState() const;
    // Camera, settings and pictures for the operations (viewer_port.cpp).
    class ViewerPort;
    static constexpr std::string_view kMinimized =
        "The viewport GPU cannot be changed while the window is minimized.";
    [[nodiscard]] std::unique_ptr<operations::Viewer> createViewerPort();
    // A click in the panel; undo can take it back.
    void changeByHand(const operations::SettingValue& value);
    void runByHand(operations::Operation operation);
    // A switch or rebuild has ended: tells who has asked for it.
    void settingDone(std::expected<void, core::Error> result);
    // Of the part of the picture that the panel leaves free; what is framed has to fit there.
    [[nodiscard]] float aspectRatio() const noexcept;
    // The camera for the whole picture, with its target in the middle of the free part.
    [[nodiscard]] render::CameraData viewCamera() const;

    bool glfwInitialized_{false};
    bool dialogsInitialized_{false};
    std::unique_ptr<render::vulkan_common::VulkanInstance> instance_;
    std::unique_ptr<render::Renderer> renderer_;
    std::unique_ptr<viewport::Viewport> viewport_;
    FramePathController framePath_;
    bool framePathRequirementsChecked_{false};  // required options apply to startup only
    int exitCode_{0};

    scene::Scene scene_;  // changed only through editor_
    scene::OrbitCamera camera_;
    scene::ObjMeshLoader loader_;
    render::RollingStats stats_;
    render::RenderPause pause_;
    RendererMirror mirror_{renderer_, pause_};
    scene::SceneEditor editor_{scene_, mirror_};
    std::unique_ptr<operations::Viewer> viewer_;
    std::unique_ptr<operations::SceneOperations> operations_;
    std::unique_ptr<assistant::CommandChat> commandChat_;
    std::unique_ptr<assistant::SentenceChat> sentenceChat_;
    std::unique_ptr<language::LanguageSetup> languageSetup_;
    std::unique_ptr<mcp::SceneTools> sceneTools_;
    std::unique_ptr<assistant::ClaudeChat> claudeChat_;
    std::unique_ptr<mcp::ExternalAccess> externalAccess_;
    assistant::Responder responder_;
    CommandTest commandTest_;
    // GPU path: the UI was drawn with a shared frame that no semaphore tells the renderer about.
    bool unsignalledRead_{false};
    ui::MessageLog messages_;
    ui::MainWindow mainWindow_;
    std::unique_ptr<assistant::Assistant> assistant_;
    VoiceTest voiceTest_;

    State state_{State::Idle};
    std::string noDeviceMessage_;
    std::unique_ptr<ModelLoad> load_;
    LoadPurpose loadPurpose_{LoadPurpose::FileOpen};
    std::deque<std::filesystem::path> pendingPaths_;  // command-line models not loaded yet
    glm::uvec2 pictureSize_{0};
    float pictureFree_{1.0F};  // the part from the left that the panel does not hide
    double lastTime_{0.0};

    // Backends and devices: the active renderer is {activeBackend_, deviceId_}; the device list
    // of the active backend is recomputed whenever the backend changes.
    std::uint32_t deviceId_{0};
    std::optional<render::BackendId> activeBackend_;
    std::vector<render::BackendDeviceList> deviceLists_;  // one per known backend, from startup
    std::vector<render::BackendAvailability> backends_;
    std::vector<render::DeviceCandidate> rendererDevices_;
    std::optional<SwitchRequest> pendingSwitch_;
    // Viewport device change: requested from the UI, performed between frames (outside
    // beginFrame/endFrame) by performViewportRebuild(); the renderer is untouched.
    std::optional<std::uint32_t> pendingViewportDevice_;
    std::vector<render::DeviceCandidate> viewportDevices_;  // cached: the list never changes
    State stateBeforeRebuild_{State::Idle};
    // The change that takes longer: by an operation, or by hand with what it was before.
    bool changedByOperation_{false};
    std::optional<operations::SettingValue> beforeChangeByHand_;

    // Debug aid: RTX_VIEWER_DUMP_FRAME=<file.ppm> writes the first frame rendered after all
    // command-line models are loaded; RTX_VIEWER_EXIT_AFTER_DUMP=1 then closes the window.
    std::optional<std::filesystem::path> dumpPath_;
    bool exitAfterDump_{false};
    // Debug aid: RTX_VIEWER_SWITCH_TEST=<n> performs n alternating backend switches (one per
    // frame, through the same path as the selector) after the command-line models are loaded,
    // logging the duration and resident memory of each; the frame dump happens afterwards.
    int switchTestRemaining_{0};
    // Debug aid: RTX_VIEWER_VIEWPORT_SWITCH_TEST=<n> performs n viewport rebuilds alternating
    // between the two first presentable devices (one per frame) after the models are loaded.
    int viewportSwitchTestRemaining_{0};
    // Debug aid: RTX_VIEWER_LOG_STATS=1 logs every refreshed stats snapshot (backend, average
    // GPU trace time, FPS) for scripted stability checks.
    bool logStats_{false};
    render::StatsSnapshot lastLogged_;
    // CPU time per frame phase (ms, summed since the last stats log line): render() incl. the
    // GPU wait and readback, uploadFrame(), and the rest of the frame (UI + present).
    struct PhaseTimes {
        double render{0.0};
        double upload{0.0};
        double other{0.0};
        double longest{0.0};  // longest time from one frame to the next
        int frames{0};
    } phases_;
    double frameStart_{0.0};
};

}  // namespace rtx::app
