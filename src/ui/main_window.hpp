#pragma once

#include "assistant/assistant.hpp"
#include "assistant/claude_chat.hpp"
#include "assistant/responder.hpp"
#include "assistant/sentence_chat.hpp"
#include "language/language_setup.hpp"
#include "mcp/external_access.hpp"
#include "operations/operation.hpp"
#include "operations/settings.hpp"
#include "render/render_stats.hpp"
#include "scene/camera.hpp"
#include "ui/messages.hpp"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The whole UI: the picture in the window, and over it the label with the frame rate, messages and
// the floating panel with Chat and Controls. This header stays free of types of the UI library.

namespace rtx::ui {

struct UiState {
    std::size_t meshCount{0};
    std::size_t instanceCount{0};
    std::optional<std::string> loadingFileName;         // set while a model is loading
    std::optional<std::string> noDeviceMessage;         // set when no capable GPU was found
    std::optional<std::string> switchingToName;         // while the renderer is exchanged
    std::optional<std::string> preparingText;           // instead of "Switching to…"
    std::optional<std::string> rebuildingViewportName;  // while the viewport GPU is exchanged
    render::StatsSnapshot stats;                        // not valid while paused
    bool paused{false};
    std::uint64_t newestChange{0};  // SceneOperations::newestChange()
    // Described only when they are shown.
    std::function<std::vector<operations::SettingInfo>()> settings;

    // Why scene and settings cannot be changed now; empty: they can.
    [[nodiscard]] std::string busyReason() const;
};

// What the panel shows and changes itself; nothing may be null.
struct AssistantParts {
    assistant::Assistant* assistant;
    assistant::Responder* responder;
    language::LanguageSetup* setup;
    assistant::SentenceChat* sentences;
    assistant::ClaudeChat* claude;
    mcp::ExternalAccess* external;
};

struct UiActions {
    bool openRequested{false};
    bool quitRequested{false};
    glm::uvec2 pictureSize{0};       // framebuffer pixels
    float pictureFree{1.0F};         // PanelLayout::pictureFree
    scene::CameraInput cameraInput;  // zero unless it is meant for the picture
    std::optional<operations::SettingValue> setting;
    std::optional<operations::Operation> operation;
};

class MainWindow {
public:
    using DrawFrameFn = std::function<void()>;

    MainWindow();
    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;
    MainWindow(MainWindow&&) = delete;
    MainWindow& operator=(MainWindow&&) = delete;
    ~MainWindow();

    // Before a frame begins; `scale`: Viewport::uiScale().
    void prepare(float scale);

    // Draws the whole UI and updates the assistant, once per frame. `drawFrame` draws the rendered
    // picture at the place that the UI has made for it.
    [[nodiscard]] UiActions draw(const UiState& state, const AssistantParts& parts,
                                 MessageLog& messages, const DrawFrameFn& drawFrame);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace rtx::ui
