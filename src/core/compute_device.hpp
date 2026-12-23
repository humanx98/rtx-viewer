#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rtx::core {

// Where speech recognition or the language model runs. GPUs are identified by
// name: the programs behind both list them themselves and offer no other common identity
// (specs/008-assistant-panel/research.md, R3).
struct ComputeDevice {
    enum class Kind : std::uint8_t { Gpu, Cpu };

    Kind kind{Kind::Cpu};
    std::string name{"CPU"};
    std::size_t occurrence{0};  // position among the GPUs with the same name

    [[nodiscard]] bool operator==(const ComputeDevice&) const = default;
};

struct GpuDescription {
    std::string name;
    bool discrete{false};
    bool integrated{false};  // neither: a software or virtual device, which is not offered
};

// Choices for the user, the default one first: discrete GPUs, integrated GPUs, CPU.
[[nodiscard]] std::vector<ComputeDevice> makeComputeDevices(std::span<const GpuDescription> gpus);

// Index of a GPU choice in another list of GPU names; nullopt when it is not there.
[[nodiscard]] std::optional<std::size_t> matchGpu(const ComputeDevice& device,
                                                  std::span<const std::string> gpuNames);

// Finds a choice by "cpu" or by a part of a GPU name, ignoring case; the first match counts.
[[nodiscard]] std::optional<std::size_t> findComputeDevice(std::span<const ComputeDevice> devices,
                                                           std::string_view text);

}  // namespace rtx::core
