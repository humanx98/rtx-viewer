#pragma once

#include "operations/viewer.hpp"

#include <optional>
#include <string>
#include <utility>
#include <vector>

// A viewer with two GPUs and all backends, without a window.
class FakeViewer final : public rtx::operations::Viewer {
public:
    static constexpr std::uint32_t kDiscrete = 1;

    FakeViewer() {
        namespace render = rtx::render;
        view.reset();
        const std::vector<render::DeviceCandidate> devices{
            {.info = {.id = 0,
                      .name = "Radeon Graphics",
                      .type = render::DeviceType::Integrated,
                      .identity = {}},
             .selectable = false,
             .reason = "no ray tracing"},
            {.info = {.id = kDiscrete,
                      .name = "Radeon RX",
                      .type = render::DeviceType::Discrete,
                      .identity = {}},
             .selectable = true,
             .reason = {}}};
        for (const render::BackendDescriptor& backend : render::knownBackends()) {
            state.backends.push_back(
                {.availability = {.backend = backend, .supported = true, .reason = {}},
                 .devices = devices});
        }
        state.renderer = rtx::operations::RendererValue{.device = kDiscrete};
        state.viewportDevices = devices;
        state.viewportDevices[0].selectable = true;
        state.viewportDevices[0].reason.clear();
        state.viewportDevice = kDiscrete;
        state.sameGpu = true;
        state.interop.buffer.available = true;
        state.interop.semaphore.available = true;
        state.interop.pipeline.available = true;
    }

    [[nodiscard]] rtx::scene::OrbitCamera camera() const override { return view; }
    void setCamera(const rtx::scene::OrbitCamera& camera) override {
        view = camera;
        ++cameraChanges;
    }
    [[nodiscard]] rtx::scene::OrbitCamera defaultCamera() const override {
        rtx::scene::OrbitCamera camera;
        camera.reset();
        return camera;
    }
    [[nodiscard]] float aspectRatio() const override { return 1.0F; }

    [[nodiscard]] rtx::operations::SettingsState settings() const override { return state; }
    [[nodiscard]] std::optional<Applied>
    apply(const rtx::operations::SettingValue& value) override {
        if (later) {
            waiting = value;
            return std::nullopt;
        }
        if (problem) {
            return std::unexpected(*problem);
        }
        set(value);
        return Applied{};
    }
    void set(const rtx::operations::SettingValue& value) {
        using namespace rtx::operations;
        if (const auto* pause = std::get_if<PauseValue>(&value); pause != nullptr) {
            state.paused = pause->paused;
        } else if (const auto* vsync = std::get_if<VsyncValue>(&value); vsync != nullptr) {
            state.vsync = vsync->on;
        } else if (const auto* renderer = std::get_if<RendererValue>(&value); renderer != nullptr) {
            state.renderer = *renderer;
        } else if (const auto* gpu = std::get_if<ViewportGpuValue>(&value); gpu != nullptr) {
            state.viewportDevice = gpu->device;
            state.sameGpu = gpu->device == state.renderer->device;
        } else {
            state.framePathChoices = std::get<FramePathValue>(value).choices;
        }
    }

    [[nodiscard]] std::expected<rtx::operations::Picture, rtx::core::Error> takePicture() override {
        return rtx::operations::Picture{.width = 4, .height = 3, .png = "png"};
    }
    [[nodiscard]] std::filesystem::path snapshotFolder() const override { return folder; }

    rtx::scene::OrbitCamera view;
    int cameraChanges{0};
    rtx::operations::SettingsState state;
    std::filesystem::path folder;
    bool later{false};  // apply() does not answer at once
    std::optional<rtx::operations::SettingValue> waiting;
    std::optional<rtx::core::Error> problem;
};
