#pragma once

#include "render/backend_registry.hpp"
#include "render/device_info.hpp"
#include "render/frame_path.hpp"
#include "render/render_stats.hpp"
#include "scene/camera.hpp"
#include "ui/messages.hpp"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// Dear ImGui layout: dockspace, File menu, Viewport and Stats panels. This header stays free of
// ImGui types so that the app layer does not depend on the UI library.

namespace rtx::ui {

struct UiState {
    std::string_view backendName;
    std::string_view gpuName;
    std::size_t meshCount{0};
    std::size_t instanceCount{0};
    std::optional<std::string> loadingFileName;  // set while a model is loading
    std::optional<std::string> noDeviceMessage;  // set when no capable GPU was found
    bool openEnabled{true};
    render::StatsSnapshot stats;
    // Backend selector: every known backend with its support state; the active one is
    // selected. Empty `activeBackend` = no renderer (NoDevice). `switchingToName` is set while
    // a switch is in progress.
    std::span<const render::BackendAvailability> backends;
    std::optional<render::BackendId> activeBackend;
    std::optional<std::string> switchingToName;
    std::optional<std::string> preparingText;  // overlay text replacing "Switching to…"
    // Renderer device list of the active backend (every device, with selectable/reason) and
    // the device in use.
    std::span<const render::DeviceCandidate> rendererDevices;
    std::optional<std::uint32_t> activeRendererDevice;
    // Viewport (presentation) section: backend name, presentable devices, device in use, and
    // the device a rebuild is moving to while it is in progress.
    std::string_view viewportBackendName;
    std::span<const render::DeviceCandidate> viewportDevices;
    std::optional<std::uint32_t> activeViewportDevice;
    std::optional<std::string> rebuildingViewportName;
    bool vsync{true};    // the presentation mode in use
    bool paused{false};  // rendering is paused; `stats` is not valid then

    // Frame path section (feature 005): availability from the self-checks, the checkboxes,
    // the effective configuration; controls are enabled only when idle on the same GPU.
    render::InteropAvailability interop;
    render::InteropUserState interopState;
    render::FrameConfiguration frameConfig;
    bool interopControlsEnabled{false};
    bool interopPossible{false};  // renderer and viewport on the same GPU
};

struct UiActions {
    bool openRequested{false};
    bool quitRequested{false};
    glm::uvec2 viewportContentSize{0};    // framebuffer pixels
    glm::ivec2 viewportContentOrigin{0};  // framebuffer pixels
    bool viewportHovered{false};
    bool viewportFocused{false};
    scene::CameraInput cameraInput;  // zero unless the panel is hovered/focused and idle
    std::optional<render::BackendId> requestedBackend;     // a supported, non-active entry clicked
    std::optional<std::uint32_t> requestedRendererDevice;  // a selectable, non-active device
    std::optional<std::uint32_t> requestedViewportDevice;  // a presentable, non-active device
    std::optional<bool> requestedVsync;                    // the VSync checkbox changed
    std::optional<render::InteropUserState> requestedInteropState;  // a checkbox changed
    std::optional<bool> requestedPause;  // the Pause / Resume button was clicked
};

class MainWindow {
public:
    using DrawFrameFn = std::function<void()>;

    // Draws the whole UI for this frame. `drawFrame` is invoked inside the Viewport panel to
    // draw the rendered image.
    UiActions draw(const UiState& state, MessageLog& messages, const DrawFrameFn& drawFrame);

private:
    void drawMenuBar(const UiState& state, UiActions& actions);
    void drawViewportPanel(const UiState& state, UiActions& actions, const DrawFrameFn& drawFrame);
    static void drawPauseButton(const UiState& state, UiActions& actions);
    void drawRendererSection(const UiState& state, UiActions& actions);
    void drawViewportSection(const UiState& state, UiActions& actions);
    void drawFramePathSection(const UiState& state, UiActions& actions);
    static void drawDeviceList(std::span<const render::DeviceCandidate> devices,
                               std::optional<std::uint32_t> active, bool enabled,
                               std::optional<std::uint32_t>& requested);
    void drawStatsPanel(const UiState& state, UiActions& actions, MessageLog& messages);
    void buildDockLayout(std::uint32_t dockspaceId);

    bool layoutBuilt_{false};
    bool dragging_{false};
};

}  // namespace rtx::ui
