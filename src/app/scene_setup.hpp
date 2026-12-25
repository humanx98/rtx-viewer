#pragma once

#include "assistant/assistant.hpp"
#include "render/render_pause.hpp"
#include "render/renderer.hpp"
#include "scene/mesh_loader.hpp"
#include "scene/model_catalog.hpp"
#include "scene/scene_editor.hpp"

#include <chrono>
#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace rtx::app {

// Passes the changes of the scene to the active renderer and asks for a new picture, also while
// rendering is paused. Without a renderer only the scene changes. Logs the time of every change.
class RendererMirror final : public scene::SceneMirror {
public:
    // Both must outlive this object; `renderer` may be null and may change.
    RendererMirror(const std::unique_ptr<render::Renderer>& renderer, render::RenderPause& pause)
        : renderer_(&renderer), pause_(&pause) {}

    [[nodiscard]] Status addMesh(const scene::SceneMesh& mesh) override;
    [[nodiscard]] Status removeMesh(scene::MeshId id) override;
    [[nodiscard]] Status addInstances(std::span<const scene::SceneInstance> instances) override;
    [[nodiscard]] Status setInstances(std::span<const scene::SceneInstance> instances) override;
    [[nodiscard]] Status removeInstance(scene::InstanceId id) override;
    [[nodiscard]] Status setPlacement(scene::InstanceId id, const glm::mat4& placement) override;

private:
    const std::unique_ptr<render::Renderer>* renderer_;
    render::RenderPause* pause_;
};

// What the renderer needs to know of `instances`: only the visible ones.
[[nodiscard]] std::vector<render::MeshInstance>
renderInstances(std::span<const scene::SceneInstance> instances);

// The models of `/add mesh`: the folder `assets` of the project (or RTX_VIEWER_ASSETS) and the
// samples.
[[nodiscard]] scene::ModelCatalog createModelCatalog(const scene::MeshLoader& loader);

// Debug aid: RTX_VIEWER_COMMANDS=<command>[;<command>...] sends messages through the chat, one per
// frame, as if they had been typed; the answers are logged. "@<seconds> <command>" is sent that
// long after the one before it, also while a message is being worked on; "@<seconds> stop" is the
// button.
class CommandTest {
public:
    CommandTest();

    [[nodiscard]] bool active() const noexcept { return !commands_.empty(); }
    // Call once per frame when the scene may change. `idle`: no message is being worked on.
    void update(assistant::Assistant& assistant, bool idle, const std::function<void()>& stop);
    // All commands are answered and their result has reached the screen.
    [[nodiscard]] bool finished() const noexcept;

private:
    struct Entry {
        std::string text;
        std::optional<double> delay;  // seconds
    };
    std::vector<Entry> commands_;
    std::chrono::steady_clock::time_point lastSent_;
    std::size_t next_{0};
    int framesAfter_{0};
};

}  // namespace rtx::app
