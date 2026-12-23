#pragma once

#include "assistant/assistant.hpp"
#include "render/render_pause.hpp"
#include "render/renderer.hpp"
#include "scene/mesh_loader.hpp"
#include "scene/model_catalog.hpp"
#include "scene/scene_editor.hpp"

#include <cstddef>
#include <expected>
#include <memory>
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

    [[nodiscard]] std::expected<void, core::Error>
    addObject(const scene::SceneObject& object) override;
    [[nodiscard]] std::expected<void, core::Error> removeObject(scene::ObjectId id) override;
    [[nodiscard]] std::expected<void, core::Error>
    setPlacement(scene::ObjectId id, const glm::mat4& placement) override;

private:
    const std::unique_ptr<render::Renderer>* renderer_;
    render::RenderPause* pause_;
};

// The models of `/add`: the folder `assets` of the project (or RTX_VIEWER_ASSETS) and the samples.
[[nodiscard]] scene::ModelCatalog createModelCatalog(const scene::MeshLoader& loader);

// Debug aid: RTX_VIEWER_COMMANDS=<command>[;<command>...] sends messages through the chat, one per
// frame, as if they had been typed; the answers are logged.
class CommandTest {
public:
    CommandTest();

    [[nodiscard]] bool active() const noexcept { return !commands_.empty(); }
    // Call once per frame when the scene may change. `idle`: no operation is waiting.
    void update(assistant::Assistant& assistant, bool idle);
    // All commands are answered and their result has reached the screen.
    [[nodiscard]] bool finished() const noexcept;

private:
    std::vector<std::string> commands_;
    std::size_t next_{0};
    int framesAfter_{0};
};

}  // namespace rtx::app
