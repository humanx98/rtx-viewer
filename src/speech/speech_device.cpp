#include "speech/speech_device.hpp"

#include <algorithm>

namespace rtx::speech {

namespace {

[[nodiscard]] char lower(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

[[nodiscard]] bool containsIgnoringCase(std::string_view text, std::string_view part) {
    return !std::ranges::search(text, part, {}, lower, lower).empty();
}

}  // namespace

std::vector<SpeechDevice> makeSpeechDevices(std::span<const GpuDescription> gpus) {
    std::vector<SpeechDevice> discrete;
    std::vector<SpeechDevice> integrated;
    for (std::size_t i = 0; i < gpus.size(); ++i) {
        const GpuDescription& gpu = gpus[i];
        if (!gpu.discrete && !gpu.integrated) {
            continue;
        }
        const auto same = std::ranges::count(gpus.first(i), gpu.name, &GpuDescription::name);
        (gpu.discrete ? discrete : integrated)
            .push_back({.kind = SpeechDevice::Kind::Gpu,
                        .name = gpu.name,
                        .occurrence = static_cast<std::size_t>(same)});
    }
    std::vector<SpeechDevice> devices = std::move(discrete);
    devices.insert(devices.end(), integrated.begin(), integrated.end());
    devices.emplace_back();  // the CPU
    return devices;
}

std::optional<std::size_t> matchGpu(const SpeechDevice& device,
                                    std::span<const std::string> gpuNames) {
    if (device.kind != SpeechDevice::Kind::Gpu) {
        return std::nullopt;
    }
    std::size_t seen = 0;
    for (std::size_t i = 0; i < gpuNames.size(); ++i) {
        if (gpuNames[i] == device.name && seen++ == device.occurrence) {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> findSpeechDevice(std::span<const SpeechDevice> devices,
                                            std::string_view text) {
    if (text.empty()) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < devices.size(); ++i) {
        const bool cpu = devices[i].kind == SpeechDevice::Kind::Cpu;
        // The CPU only by its exact name: GPU names could contain "cpu" by accident.
        if (cpu ? (text.size() == 3 && containsIgnoringCase(text, "cpu"))
                : containsIgnoringCase(devices[i].name, text)) {
            return i;
        }
    }
    return std::nullopt;
}

}  // namespace rtx::speech
