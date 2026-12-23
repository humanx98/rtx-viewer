#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rtx::speech {

// Where recognition runs. GPUs are identified by name, because the recogniser lists them itself and
// offers no other common identity (specs/008-assistant-panel/research.md, R3).
struct SpeechDevice {
    enum class Kind : std::uint8_t { Gpu, Cpu };

    Kind kind{Kind::Cpu};
    std::string name{"CPU"};
    std::size_t occurrence{0};  // position among the GPUs with the same name

    [[nodiscard]] bool operator==(const SpeechDevice&) const = default;
};

struct GpuDescription {
    std::string name;
    bool discrete{false};
    bool integrated{false};  // neither: a software or virtual device, which is not offered
};

// Choices for the user, the default one first: discrete GPUs, integrated GPUs, CPU.
[[nodiscard]] std::vector<SpeechDevice> makeSpeechDevices(std::span<const GpuDescription> gpus);

// Index of a GPU choice in the recogniser's own list of GPU names; nullopt when it is not there.
[[nodiscard]] std::optional<std::size_t> matchGpu(const SpeechDevice& device,
                                                  std::span<const std::string> gpuNames);

// Finds a choice by "cpu" or by a part of a GPU name, ignoring case; the first match counts.
[[nodiscard]] std::optional<std::size_t> findSpeechDevice(std::span<const SpeechDevice> devices,
                                                          std::string_view text);

}  // namespace rtx::speech
