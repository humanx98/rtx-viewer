#pragma once

#include "core/error.hpp"
#include "render/backend_registry.hpp"
#include "render/device_info.hpp"
#include "render/frame_path.hpp"
#include "render/render_stats.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// The settings of the viewer as data: what is set, what is possible, and why something is not
// (specs/013-viewer-control/data-model.md). Pure logic; the running viewer is behind Viewer.
namespace rtx::operations {

enum class Setting : std::uint8_t {
    Pause,
    Vsync,
    Backend,
    RendererGpu,
    ViewportGpu,
    SharedBuffer,
    SharedSemaphore,
    FramesInFlight,
};
inline constexpr std::array kSettings = {
    Setting::Pause,       Setting::Vsync,        Setting::Backend,         Setting::RendererGpu,
    Setting::ViewportGpu, Setting::SharedBuffer, Setting::SharedSemaphore, Setting::FramesInFlight,
};
// "shared-buffer", as in commands and tools.
[[nodiscard]] std::string_view settingName(Setting setting) noexcept;
// "Shared frame buffer", as in the Stats panel.
[[nodiscard]] std::string_view settingTitle(Setting setting) noexcept;
[[nodiscard]] std::optional<Setting> parseSetting(std::string_view name) noexcept;

// The one thing that a change of a setting alters, and what undo brings back.
struct PauseValue {
    bool paused{false};
};
struct VsyncValue {
    bool on{true};
};
struct RendererValue {
    render::BackendId backend{render::BackendId::VulkanRtPipeline};
    std::uint32_t device{0};
};
struct ViewportGpuValue {
    std::uint32_t device{0};
};
struct FramePathValue {
    render::InteropUserState choices;
};
using SettingValue =
    std::variant<PauseValue, VsyncValue, RendererValue, ViewportGpuValue, FramePathValue>;

// Everything that the settings depend on.
struct SettingsState {
    struct Backend {
        render::BackendAvailability availability;
        std::vector<render::DeviceCandidate> devices;
    };
    bool paused{false};
    bool vsync{true};
    bool vsyncCanBeOff{true};
    std::vector<Backend> backends;
    std::optional<RendererValue> renderer;  // nothing: no GPU can render
    std::vector<render::DeviceCandidate> viewportDevices;
    std::uint32_t viewportDevice{0};
    bool sameGpu{false};
    render::InteropAvailability interop;
    render::InteropUserState framePathChoices;
    render::FramePathOptions framePathOptions;
    render::StatsSnapshot stats;
};

struct SettingChoice {
    std::string value;   // "hiprt"
    std::string title;   // "HIPRT"; may be the same
    std::string reason;  // why it is not possible; empty when it is
    SettingValue apply;
};
struct SettingInfo {
    Setting setting{Setting::Pause};
    std::string value;   // in effect; one of the choices, or "none"
    std::string reason;  // why a level of the frame path is not in effect
    std::vector<SettingChoice> choices;
};

[[nodiscard]] SettingInfo describeSetting(const SettingsState& state, Setting setting);
[[nodiscard]] std::vector<SettingInfo> describeSettings(const SettingsState& state);

// The choice that `text` means: a value, a title, a unique part of either, "on" and the like, or
// "discrete" and "integrated" for a GPU. An error also when it is not possible.
[[nodiscard]] std::expected<SettingChoice, core::Error>
findChoice(const SettingsState& state, const SettingInfo& info, std::string_view text);

// What `state` has for the thing that `value` alters. `value` itself when there is nothing.
[[nodiscard]] SettingValue presentValue(const SettingsState& state, const SettingValue& value);
[[nodiscard]] bool sameValue(const SettingValue& a, const SettingValue& b) noexcept;
// Which setting differs between two values of the same kind.
[[nodiscard]] Setting changedSetting(const SettingValue& a, const SettingValue& b) noexcept;
// "VSync changed to off", for the history.
[[nodiscard]] std::string describeChange(const SettingsState& now, const SettingValue& before,
                                         const SettingValue& after);

}  // namespace rtx::operations
