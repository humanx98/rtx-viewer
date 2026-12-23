#include "operations/settings.hpp"

#include "render/device_selection.hpp"

#include <algorithm>
#include <cctype>
#include <format>
#include <span>
#include <utility>

namespace rtx::operations {

namespace {

constexpr std::string_view kOn = "on";
constexpr std::string_view kOff = "off";

struct Names {
    std::string_view name;
    std::string_view title;
};
constexpr std::array<Names, kSettings.size()> kNames = {{
    {.name = "pause", .title = "Pause"},
    {.name = "vsync", .title = "VSync"},
    {.name = "backend", .title = "Renderer backend"},
    {.name = "gpu", .title = "Renderer GPU"},
    {.name = "viewport-gpu", .title = "Viewport GPU"},
    {.name = "shared-buffer", .title = "Shared frame buffer"},
    {.name = "shared-semaphore", .title = "Shared semaphore"},
    {.name = "frames-in-flight", .title = "Frames in flight"},
}};

// Lower case, and without what people write differently: "Vulkan-RT" and "vulkan rt" are the same.
[[nodiscard]] std::string simplified(std::string_view text) {
    std::string result;
    for (const char c : text) {
        if (c != ' ' && c != '-' && c != '_') {
            result += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    return result;
}

[[nodiscard]] SettingInfo onOff(Setting setting, bool value, const SettingValue& on,
                                const SettingValue& off) {
    return {
        .setting = setting,
        .value = std::string{value ? kOn : kOff},
        .reason = {},
        .choices = {
            {.value = std::string{kOn}, .title = std::string{kOn}, .reason = {}, .apply = on},
            {.value = std::string{kOff}, .title = std::string{kOff}, .reason = {}, .apply = off}}};
}

[[nodiscard]] const SettingsState::Backend* findBackend(const SettingsState& state,
                                                        render::BackendId id) {
    const auto found = std::ranges::find_if(
        state.backends, [&](const auto& b) { return b.availability.backend.id == id; });
    return found == state.backends.end() ? nullptr : &*found;
}

[[nodiscard]] const render::DeviceInfo* findDevice(std::span<const render::DeviceCandidate> devices,
                                                   std::uint32_t id) {
    const auto found =
        std::ranges::find_if(devices, [&](const auto& d) { return d.info.id == id; });
    return found == devices.end() ? nullptr : &found->info;
}

[[nodiscard]] const render::DeviceInfo* rendererDevice(const SettingsState& state) {
    if (!state.renderer) {
        return nullptr;
    }
    const SettingsState::Backend* backend = findBackend(state, state.renderer->backend);
    return backend == nullptr ? nullptr : findDevice(backend->devices, state.renderer->device);
}

// Two equal cards are told apart by their number.
[[nodiscard]] std::string deviceName(std::span<const render::DeviceCandidate> devices,
                                     const render::DeviceInfo& device) {
    const auto same =
        std::ranges::count_if(devices, [&](const auto& d) { return d.info.name == device.name; });
    return same > 1 ? std::format("{} #{}", device.name, device.id) : device.name;
}

template <class MakeValue>
[[nodiscard]] SettingInfo deviceSetting(Setting setting,
                                        std::span<const render::DeviceCandidate> devices,
                                        std::optional<std::uint32_t> present, MakeValue makeValue) {
    SettingInfo info{.setting = setting, .value = "none", .reason = {}, .choices = {}};
    for (const render::DeviceCandidate& device : devices) {
        const std::string name = deviceName(devices, device.info);
        if (present == device.info.id) {
            info.value = name;
        }
        info.choices.push_back({.value = name,
                                .title = name,
                                .reason = device.selectable ? "" : device.reason,
                                .apply = makeValue(device.info.id)});
    }
    return info;
}

[[nodiscard]] SettingInfo describeBackend(const SettingsState& state) {
    SettingInfo info{.setting = Setting::Backend, .value = "none", .reason = {}, .choices = {}};
    for (const SettingsState::Backend& backend : state.backends) {
        const render::BackendDescriptor& descriptor = backend.availability.backend;
        const bool present = state.renderer && state.renderer->backend == descriptor.id;
        // The same physical GPU when the backend can use it.
        const auto device = render::defaultDeviceFor(backend.devices, rendererDevice(state));
        SettingChoice choice{.value = std::string{descriptor.cliId},
                             .title = std::string{descriptor.name},
                             .reason = backend.availability.reason,
                             .apply = present ? *state.renderer
                                              : RendererValue{.backend = descriptor.id,
                                                              .device = device.value_or(0)}};
        if (!state.renderer) {
            choice.reason = "no renderer is running";
        } else if (!device && choice.reason.empty()) {
            choice.reason = "no GPU can be used";
        }
        if (present) {
            info.value = choice.value;
        }
        info.choices.push_back(std::move(choice));
    }
    return info;
}

[[nodiscard]] SettingInfo describeFramePath(const SettingsState& state, Setting setting) {
    const auto decide = [&](const render::InteropUserState& choices) {
        return render::decideFramePath(state.sameGpu, state.interop, choices,
                                       state.framePathOptions);
    };
    const auto with = [&](bool wanted) {
        render::InteropUserState choices = state.framePathChoices;
        if (setting == Setting::SharedBuffer) {
            choices.buffer = wanted;
        } else if (setting == Setting::SharedSemaphore) {
            choices.semaphore = wanted;
        } else {
            choices.pipeline = wanted;
        }
        return choices;
    };
    // The level of this setting: in effect, and why not.
    struct Level {
        bool on{false};
        std::string reason;
    };
    const auto level = [&](const render::FrameConfiguration& config) -> Level {
        if (setting == Setting::SharedBuffer) {
            return {.on = config.onGpu, .reason = config.pathReason};
        }
        if (setting == Setting::SharedSemaphore) {
            return {.on = config.gpuSync, .reason = config.syncReason};
        }
        return {.on = config.framesInFlight == 2, .reason = config.pipelineReason};
    };
    const Level present = level(decide(state.framePathChoices));
    SettingInfo info = onOff(setting, present.on, FramePathValue{.choices = with(true)},
                             FramePathValue{.choices = with(false)});
    info.reason = state.renderer ? present.reason : "no renderer is running";
    if (info.reason == render::kReasonTurnedOff) {
        info.reason.clear();  // the value says it
    }
    const Level wanted = level(decide(with(true)));
    if (!state.renderer) {
        info.choices.front().reason = info.reason;
    } else if (!wanted.on) {
        info.choices.front().reason = wanted.reason;
    }
    if (setting == Setting::FramesInFlight) {
        std::ranges::reverse(info.choices);  // 1, 2
        for (SettingChoice& choice : info.choices) {
            choice.value = choice.value == kOn ? "2" : "1";
            choice.title = choice.value;
        }
        info.value = info.value == kOn ? "2" : "1";
    }
    return info;
}

[[nodiscard]] std::unexpected<core::Error> refuse(std::string why) {
    return core::makeError(core::ErrorCode::InvalidArgument, std::move(why));
}

[[nodiscard]] std::optional<render::DeviceType> deviceTypeOf(std::string_view text) {
    if (text == "discrete") {
        return render::DeviceType::Discrete;
    }
    if (text == "integrated") {
        return render::DeviceType::Integrated;
    }
    return std::nullopt;
}

[[nodiscard]] std::span<const render::DeviceCandidate> devicesOf(const SettingsState& state,
                                                                 Setting setting) {
    if (setting == Setting::ViewportGpu) {
        return state.viewportDevices;
    }
    if (setting == Setting::RendererGpu && state.renderer) {
        if (const auto* backend = findBackend(state, state.renderer->backend); backend != nullptr) {
            return backend->devices;
        }
    }
    return {};
}

template <class... Fs>
struct Overloaded : Fs... {
    using Fs::operator()...;
};

}  // namespace

std::string_view settingName(Setting setting) noexcept {
    return kNames[static_cast<std::size_t>(setting)].name;
}

std::string_view settingTitle(Setting setting) noexcept {
    return kNames[static_cast<std::size_t>(setting)].title;
}

std::optional<Setting> parseSetting(std::string_view name) noexcept {
    const std::string wanted = simplified(name);
    for (const Setting setting : kSettings) {
        if (simplified(settingName(setting)) == wanted ||
            simplified(settingTitle(setting)) == wanted) {
            return setting;
        }
    }
    return std::nullopt;
}

SettingInfo describeSetting(const SettingsState& state, Setting setting) {
    switch (setting) {
    case Setting::Pause: {
        SettingInfo info =
            onOff(setting, state.paused, PauseValue{.paused = true}, PauseValue{.paused = false});
        if (!state.renderer) {
            info.choices.front().reason = "no renderer is running";
        }
        return info;
    }
    case Setting::Vsync: {
        SettingInfo info =
            onOff(setting, state.vsync, VsyncValue{.on = true}, VsyncValue{.on = false});
        if (!state.vsyncCanBeOff) {
            info.choices.back().reason = "the window offers no other mode on this GPU";
        }
        return info;
    }
    case Setting::Backend:
        return describeBackend(state);
    case Setting::RendererGpu:
        return deviceSetting(setting, devicesOf(state, setting),
                             state.renderer.transform([](const auto& r) { return r.device; }),
                             [&](std::uint32_t id) {
                                 return RendererValue{.backend = state.renderer->backend,
                                                      .device = id};
                             });
    case Setting::ViewportGpu:
        return deviceSetting(setting, state.viewportDevices, state.viewportDevice,
                             [](std::uint32_t id) { return ViewportGpuValue{.device = id}; });
    case Setting::SharedBuffer:
    case Setting::SharedSemaphore:
    case Setting::FramesInFlight:
        break;
    }
    return describeFramePath(state, setting);
}

std::vector<SettingInfo> describeSettings(const SettingsState& state) {
    std::vector<SettingInfo> result;
    result.reserve(kSettings.size());
    for (const Setting setting : kSettings) {
        result.push_back(describeSetting(state, setting));
    }
    return result;
}

std::expected<SettingChoice, core::Error>
findChoice(const SettingsState& state, const SettingInfo& info, std::string_view text) {
    const std::string wanted = simplified(text);
    std::vector<const SettingChoice*> found;
    const auto collect = [&](auto matches) {
        if (found.empty()) {
            for (std::size_t i = 0; i < info.choices.size(); ++i) {
                if (matches(i)) {
                    found.push_back(&info.choices[i]);
                }
            }
        }
    };
    collect([&](std::size_t i) {
        return simplified(info.choices[i].value) == wanted ||
               simplified(info.choices[i].title) == wanted;
    });
    const bool isOn = wanted == "true" || wanted == "yes" || wanted == "1";
    if (isOn || wanted == "false" || wanted == "no" || wanted == "0") {
        collect([&](std::size_t i) { return info.choices[i].value == (isOn ? kOn : kOff); });
    }
    if (const auto type = deviceTypeOf(wanted); type) {
        const auto devices = devicesOf(state, info.setting);  // the choices are in this order
        collect([&](std::size_t i) { return i < devices.size() && devices[i].info.type == *type; });
    }
    if (wanted.size() > 1) {
        collect([&](std::size_t i) {
            return simplified(info.choices[i].value).contains(wanted) ||
                   simplified(info.choices[i].title).contains(wanted);
        });
    }
    const std::string title{settingTitle(info.setting)};
    if (found.size() != 1) {
        std::string values;
        for (const SettingChoice& choice : info.choices) {
            values += (values.empty() ? "" : ", ") + choice.value;
        }
        return refuse(std::format("{}: '{}' {}. Possible values: {}.", title, text,
                                  found.empty() ? "is not known" : "means several values",
                                  values.empty() ? "none" : values));
    }
    if (!found.front()->reason.empty()) {
        return refuse(std::format("{} cannot be {}: {}.", title, found.front()->title,
                                  found.front()->reason));
    }
    return *found.front();
}

SettingValue presentValue(const SettingsState& state, const SettingValue& value) {
    return std::visit(
        Overloaded{
            [&](const PauseValue&) -> SettingValue { return PauseValue{.paused = state.paused}; },
            [&](const VsyncValue&) -> SettingValue { return VsyncValue{.on = state.vsync}; },
            [&](const RendererValue& v) -> SettingValue { return state.renderer.value_or(v); },
            [&](const ViewportGpuValue&) -> SettingValue {
                return ViewportGpuValue{.device = state.viewportDevice};
            },
            [&](const FramePathValue&) -> SettingValue {
                return FramePathValue{.choices = state.framePathChoices};
            },
        },
        value);
}

bool sameValue(const SettingValue& a, const SettingValue& b) noexcept {
    if (a.index() != b.index()) {
        return false;
    }
    if (const auto* pause = std::get_if<PauseValue>(&a); pause != nullptr) {
        return pause->paused == std::get_if<PauseValue>(&b)->paused;
    }
    if (const auto* vsync = std::get_if<VsyncValue>(&a); vsync != nullptr) {
        return vsync->on == std::get_if<VsyncValue>(&b)->on;
    }
    if (const auto* renderer = std::get_if<RendererValue>(&a); renderer != nullptr) {
        const auto* other = std::get_if<RendererValue>(&b);
        return renderer->backend == other->backend && renderer->device == other->device;
    }
    if (const auto* viewport = std::get_if<ViewportGpuValue>(&a); viewport != nullptr) {
        return viewport->device == std::get_if<ViewportGpuValue>(&b)->device;
    }
    return std::get_if<FramePathValue>(&a)->choices == std::get_if<FramePathValue>(&b)->choices;
}

Setting changedSetting(const SettingValue& a, const SettingValue& b) noexcept {
    if (std::holds_alternative<PauseValue>(a)) {
        return Setting::Pause;
    }
    if (std::holds_alternative<VsyncValue>(a)) {
        return Setting::Vsync;
    }
    if (const auto* before = std::get_if<RendererValue>(&a); before != nullptr) {
        const auto* after = std::get_if<RendererValue>(&b);
        return after != nullptr && before->backend == after->backend ? Setting::RendererGpu
                                                                     : Setting::Backend;
    }
    if (std::holds_alternative<ViewportGpuValue>(a)) {
        return Setting::ViewportGpu;
    }
    const auto* before = std::get_if<FramePathValue>(&a);
    const auto* after = std::get_if<FramePathValue>(&b);
    if (before != nullptr && after != nullptr) {
        if (before->choices.buffer != after->choices.buffer) {
            return Setting::SharedBuffer;
        }
        if (before->choices.semaphore != after->choices.semaphore) {
            return Setting::SharedSemaphore;
        }
    }
    return Setting::FramesInFlight;
}

std::string describeChange(const SettingsState& now, const SettingValue& before,
                           const SettingValue& after) {
    const SettingInfo info = describeSetting(now, changedSetting(before, after));
    std::string value = info.value;
    for (const SettingChoice& choice : info.choices) {
        if (choice.value == info.value) {
            value = choice.title;
        }
    }
    return std::format("{} changed to {}", settingTitle(info.setting), value);
}

}  // namespace rtx::operations
