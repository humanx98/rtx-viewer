#include "app/scene_setup.hpp"

#include "core/log.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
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

template <class Change>
[[nodiscard]] std::expected<void, core::Error> timed(std::string_view what, scene::ObjectId id,
                                                     Change change) {
    const auto start = std::chrono::steady_clock::now();
    std::expected<void, core::Error> result = change();
    const std::chrono::duration<double, std::milli> time = std::chrono::steady_clock::now() - start;
    if (result) {
        core::logInfo("Scene: {} object {} in {:.2f} ms", what, id.value, time.count());
    } else {
        core::logError("Scene: {} object {} failed: {}", what, id.value, result.error().message);
    }
    return result;
}

}  // namespace

std::expected<void, core::Error> RendererMirror::addObject(const scene::SceneObject& object) {
    pause_->invalidate();
    if (*renderer_ == nullptr) {
        return {};
    }
    return timed("added", object.id,
                 [&] { return (*renderer_)->addObject(object.id, object.mesh, object.placement); });
}

std::expected<void, core::Error> RendererMirror::removeObject(scene::ObjectId id) {
    pause_->invalidate();
    if (*renderer_ == nullptr) {
        return {};
    }
    return timed("removed", id, [&] { return (*renderer_)->removeObject(id); });
}

std::expected<void, core::Error> RendererMirror::setPlacement(scene::ObjectId id,
                                                              const glm::mat4& placement) {
    pause_->invalidate();
    if (*renderer_ == nullptr) {
        return {};
    }
    return timed("placed", id, [&] { return (*renderer_)->setPlacement(id, placement); });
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
