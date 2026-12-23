#include "ui/main_window.hpp"

#include "ui/assistant_panel.hpp"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace rtx::ui {

namespace {

constexpr const char* kViewportTitle = "Viewport";
constexpr const char* kStatsTitle = "Stats";
constexpr ImU32 kPausedColor = IM_COL32(255, 200, 80, 255);

void centeredText(ImVec2 origin, ImVec2 size, const std::string& text, ImU32 color) {
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float wrapWidth = std::max(100.0F, size.x - 40.0F);
    const ImVec2 textSize = ImGui::CalcTextSize(text.c_str(), nullptr, false, wrapWidth);
    const ImVec2 pos{origin.x + ((size.x - textSize.x) * 0.5F),
                     origin.y + ((size.y - textSize.y) * 0.5F)};
    drawList->AddText(ImGui::GetFont(), ImGui::GetFontSize(), pos, color, text.c_str(), nullptr,
                      wrapWidth);
}

}  // namespace

void MainWindow::buildDockLayout(std::uint32_t dockspaceId) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::DockBuilderRemoveNode(dockspaceId);
    ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspaceId, viewport->WorkSize);

    ImGuiID center = 0;
    const ImGuiID right =
        ImGui::DockBuilderSplitNode(dockspaceId, ImGuiDir_Right, 0.25F, nullptr, &center);
    // The Assistant gets a column of its own between the Viewport and Stats.
    const ImGuiID assistant =
        ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.3F, nullptr, &center);
    ImGui::DockBuilderDockWindow(kStatsTitle, right);
    ImGui::DockBuilderDockWindow(kAssistantTitle, assistant);
    ImGui::DockBuilderDockWindow(kViewportTitle, center);
    ImGui::DockBuilderFinish(dockspaceId);
    layoutBuilt_ = true;
}

UiActions MainWindow::draw(const UiState& state, MessageLog& messages,
                           const DrawFrameFn& drawFrame) {
    UiActions actions;

    drawMenuBar(state, actions);

    const ImGuiViewport* mainViewport = ImGui::GetMainViewport();
    const ImGuiID dockspaceId = ImGui::GetID("MainDockspace");
    ImGui::DockSpaceOverViewport(dockspaceId, mainViewport, ImGuiDockNodeFlags_None);
    if (!layoutBuilt_) {
        buildDockLayout(dockspaceId);
    }

    drawViewportPanel(state, actions, drawFrame);
    drawStatsPanel(state, actions, messages);
    return actions;
}

void MainWindow::drawMenuBar(const UiState& state, UiActions& actions) {
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("Open OBJ...", "Ctrl+O", false, state.openEnabled)) {
                actions.openRequested = true;
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Quit", "Ctrl+Q")) {
                actions.quitRequested = true;
            }
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }
    if (!ImGui::GetIO().WantTextInput) {
        if (state.openEnabled && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O)) {
            actions.openRequested = true;
        }
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Q)) {
            actions.quitRequested = true;
        }
    }
}

void MainWindow::drawViewportPanel(const UiState& state, UiActions& actions,
                                   const DrawFrameFn& drawFrame) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0F, 0.0F));
    const bool open =
        ImGui::Begin(kViewportTitle, nullptr,
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                         ImGuiWindowFlags_NoCollapse);
    ImGui::PopStyleVar();
    if (!open) {
        ImGui::End();
        dragging_ = false;
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 scale = io.DisplayFramebufferScale;
    actions.viewportContentSize = {
        static_cast<std::uint32_t>(std::max(0.0F, std::floor(avail.x * scale.x))),
        static_cast<std::uint32_t>(std::max(0.0F, std::floor(avail.y * scale.y)))};
    actions.viewportContentOrigin = {static_cast<std::int32_t>(std::lround(pos.x * scale.x)),
                                     static_cast<std::int32_t>(std::lround(pos.y * scale.y))};
    actions.viewportHovered = ImGui::IsWindowHovered();
    actions.viewportFocused = ImGui::IsWindowFocused();

    if (state.noDeviceMessage) {
        centeredText(pos, avail, *state.noDeviceMessage, IM_COL32(255, 180, 120, 255));
    } else {
        drawFrame();
    }

    const bool loading = state.loadingFileName.has_value();
    const bool switching = state.switchingToName.has_value();
    const bool rebuilding = state.rebuildingViewportName.has_value();
    if (loading || switching || rebuilding) {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(pos, ImVec2(pos.x + avail.x, pos.y + avail.y),
                                IM_COL32(0, 0, 0, 110));
        std::string text;
        if (loading) {
            text = "Loading " + *state.loadingFileName + "…";
        } else if (switching) {
            text = state.preparingText ? *state.preparingText
                                       : "Switching to " + *state.switchingToName + "…";
        } else {
            text = "Rebuilding viewport on " + *state.rebuildingViewportName + "…";
        }
        centeredText(pos, avail, text, IM_COL32(255, 255, 255, 255));
    }

    // Camera input: only while the panel is hovered or focused, and only when idle.
    const bool inputAllowed = !loading && !switching && !rebuilding && !state.noDeviceMessage;
    if (inputAllowed) {
        if (actions.viewportHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            dragging_ = true;
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            dragging_ = false;
        }
        if (dragging_) {
            actions.cameraInput.dragDelta = {io.MouseDelta.x, io.MouseDelta.y};
        }
        if ((actions.viewportHovered || actions.viewportFocused) && !io.WantTextInput) {
            actions.cameraInput.forward = ImGui::IsKeyDown(ImGuiKey_W);
            actions.cameraInput.back = ImGui::IsKeyDown(ImGuiKey_S);
            actions.cameraInput.left = ImGui::IsKeyDown(ImGuiKey_A);
            actions.cameraInput.right = ImGui::IsKeyDown(ImGuiKey_D);
        }
    } else {
        dragging_ = false;
    }

    ImGui::End();
}

void MainWindow::drawDeviceList(std::span<const render::DeviceCandidate> devices,
                                std::optional<std::uint32_t> active, bool enabled,
                                std::optional<std::uint32_t>& requested) {
    ImGui::TextDisabled("Device");
    for (const render::DeviceCandidate& entry : devices) {
        const bool isActive = active && *active == entry.info.id;
        const bool canSelect = enabled && entry.selectable;
        ImGui::BeginDisabled(!canSelect);
        ImGui::PushID(static_cast<int>(entry.info.id));
        if (ImGui::RadioButton(entry.info.name.c_str(), isActive) && !isActive && canSelect) {
            requested = entry.info.id;
        }
        ImGui::PopID();
        ImGui::EndDisabled();
        if (!entry.selectable) {
            // The reason as a tooltip over the (disabled) radio and over the short text.
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("%s", entry.reason.c_str());
            }
            ImGui::SameLine();
            ImGui::TextDisabled("(%s)", entry.reason.c_str());
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("%s", entry.reason.c_str());
            }
        }
    }
}

void MainWindow::drawViewportSection(const UiState& state, UiActions& actions) {
    ImGui::SeparatorText("Viewport");
    ImGui::PushID("viewport");  // device ids repeat between the Renderer and Viewport lists
    const bool enabled = !state.loadingFileName.has_value() && !state.switchingToName.has_value() &&
                         !state.rebuildingViewportName.has_value();
    // Presentation backend group: a single entry today, same control as the renderer group.
    ImGui::BeginDisabled(true);
    const std::string backendLabel = state.viewportBackendName.empty()
                                         ? std::string{"(none)"}
                                         : std::string{state.viewportBackendName};
    ImGui::PushID("viewport-backend");
    ImGui::RadioButton(backendLabel.c_str(), true);
    ImGui::PopID();
    ImGui::EndDisabled();
    drawDeviceList(state.viewportDevices, state.activeViewportDevice, enabled,
                   actions.requestedViewportDevice);
    bool vsync = state.vsync;
    if (ImGui::Checkbox("VSync", &vsync)) {
        actions.requestedVsync = vsync;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Limits the frame rate to the display refresh.\n"
                          "Switch it off to compare backend performance.");
    }
    std::string device = "none";
    for (const render::DeviceCandidate& d : state.viewportDevices) {
        if (state.activeViewportDevice && d.info.id == *state.activeViewportDevice) {
            device = d.info.name;
        }
    }
    ImGui::Text("Viewport: %s on %s", backendLabel.c_str(), device.c_str());
    ImGui::PopID();
}

void MainWindow::drawFramePathSection(const UiState& state, UiActions& actions) {
    ImGui::SeparatorText("Frame path");
    ImGui::PushID("frame-path");
    render::InteropUserState edited = state.interopState;
    bool changed = false;

    // One row per level: checkbox, then the availability text; a level is enabled only when
    // the viewer is idle, the level is available and the level above it is in effect.
    // The checkbox shows the effective state of the level (a level that is unavailable or
    // blocked by the level above is shown off); a click changes the user's choice for it.
    const auto row = [&](const char* label, bool effective, bool& choice,
                         const render::LevelAvailability& avail, bool lowerLevelOn, bool forced,
                         const std::string& via) {
        const bool enabled =
            state.interopControlsEnabled && avail.available && lowerLevelOn && !forced;
        bool shown = effective;
        ImGui::BeginDisabled(!enabled);
        if (ImGui::Checkbox(label, &shown) && enabled) {
            choice = shown;
            changed = true;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        std::string text;
        if (forced) {
            text = "(forced by option)";
        } else if (!avail.available) {
            text = "unavailable (" + avail.reason + ")";
        } else if (!lowerLevelOn) {
            text = "available (needs the level above)";
        } else {
            text = via.empty() ? "available" : "available (via " + via + ")";
        }
        ImGui::TextDisabled("%s", text.c_str());
        if (!avail.reason.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", avail.reason.c_str());
        }
    };
    const render::FrameConfiguration& config = state.frameConfig;
    const bool pathForced = config.pathReason == render::kReasonForcedByOption;
    const bool syncForced = config.syncReason == render::kReasonForcedByOption;
    const bool pipelineForced = config.pipelineReason == render::kReasonForcedByOption;
    row("Shared frame buffer", config.onGpu, edited.buffer, state.interop.buffer, true, pathForced,
        state.interop.bufferVia);
    row("Shared semaphore", config.gpuSync, edited.semaphore, state.interop.semaphore, config.onGpu,
        syncForced, {});
    row("Frames in flight (2)", config.framesInFlight == 2, edited.pipeline, state.interop.pipeline,
        config.gpuSync, pipelineForced, {});
    if (changed) {
        actions.requestedInteropState = edited;
    }

    if (config.onGpu) {
        ImGui::TextUnformatted("Frame path: GPU");
    } else {
        ImGui::Text("Frame path: CPU (%s)", config.pathReason.c_str());
    }
    if (config.gpuSync) {
        ImGui::TextUnformatted("Sync: semaphore");
    } else {
        ImGui::Text("Sync: CPU wait (%s)", config.syncReason.c_str());
    }
    ImGui::Text("Frames in flight: %u", config.framesInFlight);
    ImGui::PopID();
}

void MainWindow::drawRendererSection(const UiState& state, UiActions& actions) {
    ImGui::SeparatorText("Renderer");
    ImGui::PushID("renderer");  // device ids repeat between the Renderer and Viewport lists
    const bool groupEnabled =
        state.activeBackend.has_value() && !state.loadingFileName.has_value() &&
        !state.switchingToName.has_value() && !state.rebuildingViewportName.has_value();
    for (const render::BackendAvailability& entry : state.backends) {
        const bool active = state.activeBackend && *state.activeBackend == entry.backend.id;
        const bool enabled = groupEnabled && entry.supported;
        ImGui::BeginDisabled(!enabled);
        const std::string label{entry.backend.name};
        if (ImGui::RadioButton(label.c_str(), active) && !active && enabled) {
            actions.requestedBackend = entry.backend.id;
        }
        ImGui::EndDisabled();
        if (!entry.supported) {
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("%s", entry.reason.c_str());
            }
            ImGui::SameLine();
            ImGui::TextDisabled("(%s)", entry.reason.c_str());
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("%s", entry.reason.c_str());
            }
        }
    }
    drawDeviceList(state.rendererDevices, state.activeRendererDevice, groupEnabled,
                   actions.requestedRendererDevice);
    if (state.activeBackend) {
        ImGui::Text("Renderer: %.*s on %.*s", static_cast<int>(state.backendName.size()),
                    state.backendName.data(), static_cast<int>(state.gpuName.size()),
                    state.gpuName.data());
    } else {
        ImGui::TextUnformatted("Renderer: none");
    }
    ImGui::PopID();
}

void MainWindow::drawPauseButton(const UiState& state, UiActions& actions) {
    ImGui::BeginDisabled(state.noDeviceMessage.has_value());
    if (ImGui::Button(state.paused ? "Resume###pause" : "Pause###pause",
                      ImVec2(ImGui::GetFontSize() * 6.0F, 0.0F))) {
        actions.requestedPause = !state.paused;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", state.paused
                                    ? "Continues rendering."
                                    : "Stops rendering; the last frame stays visible.\n"
                                      "Mouse and keys do not move the camera while paused.");
    }
    if (state.paused) {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, kPausedColor);
        ImGui::TextUnformatted("Rendering is paused");
        ImGui::PopStyleColor();
    }
}

void MainWindow::drawStatsPanel(const UiState& state, UiActions& actions, MessageLog& messages) {
    if (ImGui::Begin(kStatsTitle, nullptr, ImGuiWindowFlags_NoCollapse)) {
        drawPauseButton(state, actions);
        drawRendererSection(state, actions);
        drawViewportSection(state, actions);
        drawFramePathSection(state, actions);
        if (state.stats.valid) {
            ImGui::Text("GPU trace time (avg 0.5 s): %.2f ms", state.stats.avgGpuMs);
            ImGui::Text("FPS: %.0f", state.stats.fps);
        } else {
            ImGui::TextUnformatted("GPU trace time (avg 0.5 s): —");
            ImGui::TextUnformatted("FPS: —");
        }
        ImGui::Text("Meshes: %zu, instances: %zu", state.meshCount, state.instanceCount);
        if (state.loadingFileName) {
            ImGui::TextDisabled("Loading %s...", state.loadingFileName->c_str());
        }
        messages.draw();
    }
    ImGui::End();
}

}  // namespace rtx::ui
