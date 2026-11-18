#pragma once

#include "render/backend_registry.hpp"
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
    std::size_t objectCount{0};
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
};

struct UiActions {
    bool openRequested{false};
    bool quitRequested{false};
    glm::uvec2 viewportContentSize{0};    // framebuffer pixels
    glm::ivec2 viewportContentOrigin{0};  // framebuffer pixels
    bool viewportHovered{false};
    bool viewportFocused{false};
    scene::CameraInput cameraInput;  // zero unless the panel is hovered/focused and idle
    std::optional<render::BackendId> requestedBackend;  // a supported, non-active entry clicked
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
    void drawBackendSelector(const UiState& state, UiActions& actions);
    void drawStatsPanel(const UiState& state, UiActions& actions, MessageLog& messages);
    void buildDockLayout(std::uint32_t dockspaceId);

    bool layoutBuilt_{false};
    bool dragging_{false};
};

}  // namespace rtx::ui
