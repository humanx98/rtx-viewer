#include "app/scene_setup.hpp"

#include "assistant/commands.hpp"
#include "core/log.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <string_view>
#include <system_error>
#include <utility>

namespace rtx::app {

namespace {

// With two frames in flight a change is on the screen two frames later.
constexpr int kFramesUntilVisible = 3;

[[nodiscard]] std::string environment(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr ? value : "";
}

// `what`: "placed instance 3".
template <class Change>
[[nodiscard]] std::expected<void, core::Error> timed(const std::string& what, Change change) {
    const auto start = std::chrono::steady_clock::now();
    std::expected<void, core::Error> result = change();
    const std::chrono::duration<double, std::milli> time = std::chrono::steady_clock::now() - start;
    if (result) {
        core::logInfo("Scene: {} in {:.2f} ms", what, time.count());
    } else {
        core::logError("Scene: {} failed: {}", what, result.error().message);
    }
    return result;
}

}  // namespace

std::vector<render::MeshInstance> renderInstances(std::span<const scene::SceneInstance> instances) {
    std::vector<render::MeshInstance> result;
    result.reserve(instances.size());
    for (const scene::SceneInstance& instance : instances) {
        result.push_back(
            {.id = instance.id, .mesh = instance.mesh, .placement = instance.placement});
    }
    return result;
}

RendererMirror::Status RendererMirror::addMesh(const scene::SceneMesh& mesh) {
    if (*renderer_ == nullptr) {
        return {};
    }
    return timed(std::format("added mesh {}", mesh.id.value),
                 [&] { return (*renderer_)->addMesh(mesh.id, mesh.geometry); });
}

RendererMirror::Status RendererMirror::removeMesh(scene::MeshId id) {
    pause_->invalidate();
    if (*renderer_ == nullptr) {
        return {};
    }
    return timed(std::format("removed mesh {}", id.value),
                 [&] { return (*renderer_)->removeMesh(id); });
}

RendererMirror::Status
RendererMirror::addInstances(std::span<const scene::SceneInstance> instances) {
    pause_->invalidate();
    if (*renderer_ == nullptr) {
        return {};
    }
    return timed(
        std::format("added {} instance(s) from {}", instances.size(), instances.front().id.value),
        [&] { return (*renderer_)->addInstances(renderInstances(instances)); });
}

RendererMirror::Status RendererMirror::removeInstance(scene::InstanceId id) {
    pause_->invalidate();
    if (*renderer_ == nullptr) {
        return {};
    }
    return timed(std::format("removed instance {}", id.value),
                 [&] { return (*renderer_)->removeInstance(id); });
}

RendererMirror::Status RendererMirror::setPlacement(scene::InstanceId id,
                                                    const glm::mat4& placement) {
    pause_->invalidate();
    if (*renderer_ == nullptr) {
        return {};
    }
    return timed(std::format("placed instance {}", id.value),
                 [&] { return (*renderer_)->setPlacement(id, placement); });
}

scene::ModelCatalog createModelCatalog(const scene::MeshLoader& loader) {
    const auto project = std::filesystem::path{RTX_PROJECT_DIR}.make_preferred();
    scene::ModelFolders folders{
        .assets = project / "assets",
        .samples = project / "tests" / "data",
        .sampleNames = {"cornellpot", "cube", "lucy"},
        .extensions = {loader.extensions().begin(), loader.extensions().end()},
    };
    if (const std::string assets = environment("RTX_VIEWER_ASSETS"); !assets.empty()) {
        folders.assets = assets;
        std::error_code ec;
        if (!std::filesystem::is_directory(folders.assets, ec)) {
            core::logWarn("RTX_VIEWER_ASSETS: there is no folder '{}'", assets);
        }
    }
    return scene::ModelCatalog{std::move(folders)};
}

CommandTest::CommandTest() {
    const std::string list = environment("RTX_VIEWER_COMMANDS");
    std::string_view rest = list;
    while (!rest.empty()) {
        const std::size_t end = rest.find(';');
        commands_.emplace_back(rest.substr(0, end));
        rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
    }
}

void CommandTest::update(assistant::Assistant& assistant, bool idle) {
    // Around a sentence everything happens in order, as if the user waited for the answers.
    const auto isSentence = [&](std::size_t i) {
        return i < commands_.size() && !assistant::isCommand(commands_[i]);
    };
    if (!idle && (isSentence(next_) || (next_ > 0 && isSentence(next_ - 1)))) {
        return;
    }
    if (next_ < commands_.size()) {
        core::logInfo("chat < {}", commands_[next_]);
        assistant.draft().text = commands_[next_++];
        assistant.send();
        framesAfter_ = 0;
    } else if (idle && framesAfter_ < kFramesUntilVisible) {
        ++framesAfter_;
    }
}

bool CommandTest::finished() const noexcept {
    return !active() || (next_ == commands_.size() && framesAfter_ == kFramesUntilVisible);
}

}  // namespace rtx::app
