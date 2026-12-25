// Camera, settings and pictures of the running application for the operations of the chat
// (specs/013-viewer-control/plan.md).

#include "app/application.hpp"
#include "core/path_text.hpp"
#include "core/png.hpp"
#include "render/backend_registry.hpp"
#include "render/device_selection.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace rtx::app {

namespace {

template <class... Fs>
struct Overloaded : Fs... {
    using Fs::operator()...;
};

}  // namespace

class Application::ViewerPort final : public operations::Viewer {
public:
    // `app` must outlive this object.
    explicit ViewerPort(Application& app) : app_(&app) {}

    [[nodiscard]] scene::OrbitCamera camera() const override { return app_->camera_; }
    void setCamera(const scene::OrbitCamera& camera) override {
        app_->camera_ = camera;
        app_->pause_.invalidate();
    }
    [[nodiscard]] scene::OrbitCamera defaultCamera() const override {
        scene::OrbitCamera camera = app_->camera_;
        camera.reset(app_->aspectRatio());
        return camera;
    }
    [[nodiscard]] float aspectRatio() const override { return app_->aspectRatio(); }

    [[nodiscard]] operations::SettingsState settings() const override;
    [[nodiscard]] std::optional<Applied> apply(const operations::SettingValue& value) override;

    [[nodiscard]] std::expected<operations::Picture, core::Error> takePicture() override {
        constexpr render::Extent2D kWithoutViewport{.width = 1280, .height = 720};
        const glm::uvec2 size = app_->pictureSize_;
        const render::Extent2D extent = size.x > 0 && size.y > 0
                                            ? render::Extent2D{.width = size.x, .height = size.y}
                                            : kWithoutViewport;
        return app_->tracePicture(extent).transform([&](std::string png) {
            return operations::Picture{
                .width = extent.width, .height = extent.height, .png = std::move(png)};
        });
    }
    [[nodiscard]] std::filesystem::path snapshotFolder() const override {
        return std::filesystem::path{RTX_PROJECT_DIR}.make_preferred() / "snapshots";
    }

private:
    Application* app_;
};

operations::SettingsState Application::ViewerPort::settings() const {
    const Application& app = *app_;
    operations::SettingsState state{
        .paused = app.pause_.paused(),
        .vsync = app.viewport_->vsync(),
        .vsyncCanBeOff = app.viewport_->vsyncCanBeOff(),
        .backends = {},
        .renderer = {},
        .viewportDevices = app.viewportDevices_,
        .viewportDevice = app.viewport_->presentDeviceId(),
        .sameGpu = app.framePath_.sameGpu(),
        .interop = app.framePath_.availability(),
        .framePathChoices = app.framePath_.userState(),
        .framePathOptions = app.framePath_.options(),
        .stats = {},
    };
    for (const render::BackendAvailability& backend : app.backends_) {
        state.backends.push_back(
            {.availability = backend,
             .devices = render::evaluateDevices(app.devicesFor(backend.backend.id),
                                                backend.backend.requirements)});
    }
    if (app.activeBackend_ && app.renderer_ != nullptr) {
        state.renderer =
            operations::RendererValue{.backend = *app.activeBackend_, .device = app.deviceId_};
    }
    if (!state.paused) {
        state.stats = app_->stats_.snapshot();
    }
    return state;
}

std::optional<operations::Viewer::Applied>
Application::ViewerPort::apply(const operations::SettingValue& value) {
    Application& app = *app_;
    // `requested`: the state of the application while the change is waiting.
    const auto later = [&](State requested) -> std::optional<Applied> {
        if (app.state_ == requested) {
            app.changedByOperation_ = true;
            return std::nullopt;
        }
        return core::makeError(core::ErrorCode::Busy, "This cannot be changed at the moment.");
    };
    return std::visit(Overloaded{
                          [&](const operations::PauseValue& v) -> std::optional<Applied> {
                              if (v.paused != app.pause_.paused()) {
                                  app.setPaused(v.paused);
                              }
                              return Applied{};
                          },
                          [&](const operations::VsyncValue& v) -> std::optional<Applied> {
                              app.viewport_->setVsync(v.on);
                              return Applied{};
                          },
                          [&](const operations::FramePathValue& v) -> std::optional<Applied> {
                              app.framePath_.setUserState(v.choices);
                              return Applied{};
                          },
                          [&](const operations::RendererValue& v) -> std::optional<Applied> {
                              if (app.activeBackend_ == v.backend && app.deviceId_ == v.device) {
                                  return Applied{};
                              }
                              if (!app.activeBackend_) {
                                  return core::makeError(core::ErrorCode::NoCapableDevice,
                                                         "No renderer is running.");
                              }
                              app.requestSwitch({.backend = v.backend, .deviceId = v.device});
                              return later(State::Switching);
                          },
                          [&](const operations::ViewportGpuValue& v) -> std::optional<Applied> {
                              if (v.device == app.viewport_->presentDeviceId()) {
                                  return Applied{};
                              }
                              if (app.viewport_->minimized()) {
                                  return core::makeError(core::ErrorCode::Busy,
                                                         std::string{kMinimized});
                              }
                              app.requestViewportDevice(v.device);
                              return later(State::RebuildingViewport);
                          },
                      },
                      value);
}

std::unique_ptr<operations::Viewer> Application::createViewerPort() {
    return std::make_unique<ViewerPort>(*this);
}

void Application::changeByHand(const operations::SettingValue& value) {
    const operations::SettingValue before = operations::presentValue(viewer_->settings(), value);
    // Pause and VSync do not have to wait for a switch.
    const bool immediate = std::holds_alternative<operations::PauseValue>(value) ||
                           std::holds_alternative<operations::VsyncValue>(value);
    const bool switching = state_ == State::Switching || state_ == State::RebuildingViewport;
    if (operations::sameValue(before, value) || (switching && !immediate)) {
        return;
    }
    const auto applied = viewer_->apply(value);
    if (!applied) {
        changedByOperation_ = false;
        beforeChangeByHand_ = before;
    } else if (*applied) {
        operations_->settingChangedByHand(before);
    }
}

void Application::runByHand(operations::Operation operation) {
    const auto* undo = std::get_if<operations::Undo>(&operation);
    const std::uint64_t mark = undo != nullptr ? undo->only.value_or(0) : 0;
    operations_->submit(std::move(operation), [this, mark](const operations::Result& result) {
        if (!result) {
            messages_.add(result.error().message);
            return;
        }
        if (const auto* saved = std::get_if<operations::SnapshotSaved>(&*result);
            saved != nullptr) {
            messages_.showNote("Saved " + core::utf8(saved->path.parent_path().filename() /
                                                     saved->path.filename()));
        } else if (const auto* undone = std::get_if<operations::ChangeUndone>(&*result);
                   undone != nullptr) {
            if (mark != 0) {
                assistant_->markUndone(mark);
            } else {
                messages_.showNote("Taken back: " + undone->what);
            }
            for (const std::string& problem : undone->problems) {
                messages_.add(problem);
            }
            if (undone->changedSource) {
                messages_.showNote("A mesh came back with new content: its file has changed.");
            }
        }
    });
}

void Application::settingDone(std::expected<void, core::Error> result) {
    const auto before = std::exchange(beforeChangeByHand_, std::nullopt);
    if (std::exchange(changedByOperation_, false)) {
        operations_->settingApplied(std::move(result));
    } else if (before && result) {
        operations_->settingChangedByHand(*before);
    }
}

std::expected<std::string, core::Error> Application::tracePicture(render::Extent2D extent) {
    if (renderer_ == nullptr) {
        return core::makeError(core::ErrorCode::NoCapableDevice,
                               "There is no picture: no GPU can render the scene");
    }
    // Through the CPU path whatever the window uses.
    const float aspect = static_cast<float>(extent.width) / static_cast<float>(extent.height);
    auto result = renderer_->render(render::makeCameraData(camera_, aspect), extent);
    if (!result) {
        return std::unexpected(std::move(result.error()));
    }
    std::vector<std::uint8_t> rgb;
    rgb.reserve(extent.pixelCount() * 3);
    for (const glm::vec4& pixel : result->frame.pixels) {
        for (int c = 0; c < 3; ++c) {
            rgb.push_back(
                static_cast<std::uint8_t>(std::lround(std::clamp(pixel[c], 0.0F, 1.0F) * 255.0F)));
        }
    }
    return core::encodePng(extent.width, extent.height, rgb);
}

std::expected<mcp::ToolResult, core::Error> Application::takeSnapshot() {
    constexpr float kLongestSide = 768.0F;
    const float aspect = aspectRatio() / pictureFree_;
    const auto side = [](float length) {
        return static_cast<std::uint32_t>(std::max(1L, std::lround(length)));
    };
    const render::Extent2D extent{.width = side(kLongestSide * std::min(1.0F, aspect)),
                                  .height = side(kLongestSide / std::max(1.0F, aspect))};
    const auto text = [](const glm::vec3& v) {
        return std::format("[{:.2f}, {:.2f}, {:.2f}]", v.x, v.y, v.z);
    };
    return tracePicture(extent).transform([&](std::string png) {
        return mcp::ToolResult{
            .text = std::format(
                "The scene as the user sees it now, {}x{} pixels. Camera at {}, looking at {}. "
                "Directions in the scene: right in the picture is {}, away from the camera is {}. "
                "Colours show the direction of the surface.",
                extent.width, extent.height, text(camera_.eye()), text(camera_.target),
                text(camera_.right()), text(camera_.forward())),
            .png = std::move(png)};
    });
}

}  // namespace rtx::app
