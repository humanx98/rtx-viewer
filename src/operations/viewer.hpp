#pragma once

#include "core/error.hpp"
#include "operations/settings.hpp"
#include "scene/camera.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>

namespace rtx::operations {

struct Picture {
    std::uint32_t width{0};
    std::uint32_t height{0};
    std::string png;
};

// The running viewer as the operations see it: camera, settings and picture. No checks and no
// history; SceneOperations has both.
class Viewer {
public:
    Viewer() = default;
    Viewer(const Viewer&) = delete;
    Viewer& operator=(const Viewer&) = delete;
    Viewer(Viewer&&) = delete;
    Viewer& operator=(Viewer&&) = delete;
    virtual ~Viewer() = default;

    [[nodiscard]] virtual scene::OrbitCamera camera() const = 0;
    // Also gives a new picture while rendering is paused.
    virtual void setCamera(const scene::OrbitCamera& camera) = 0;
    // The view of the start.
    [[nodiscard]] virtual scene::OrbitCamera defaultCamera() const = 0;
    [[nodiscard]] virtual float aspectRatio() const = 0;

    [[nodiscard]] virtual SettingsState settings() const = 0;
    using Applied = std::expected<void, core::Error>;
    // Nothing: it takes longer, and SceneOperations::settingApplied() is called when it is done.
    // After an error the viewer is as it was. ErrorCode::Busy: it is possible at another time.
    [[nodiscard]] virtual std::optional<Applied> apply(const SettingValue& value) = 0;

    // The scene as the user sees it, in the size of the Viewport.
    [[nodiscard]] virtual std::expected<Picture, core::Error> takePicture() = 0;
    // The only folder where pictures may be saved. It does not have to exist.
    [[nodiscard]] virtual std::filesystem::path snapshotFolder() const = 0;
};

}  // namespace rtx::operations
