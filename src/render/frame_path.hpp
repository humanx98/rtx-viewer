#pragma once

#include "render/renderer.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// Pure CPU policy of the GPU frame path (feature 005): which of the three layered levels —
// shared frame buffer, shared semaphore, frames in flight — are in effect, from the device
// pair, the run-time self-checks, the user's checkboxes and the startup options. No GPU API
// types. See specs/005-gpu-frame-path/data-model.md.

namespace rtx::render {

// The handle kinds of this platform in the order the self-check tries them.
[[nodiscard]] std::span<const HandleKind> platformHandleKinds() noexcept;
// "opaque fd" | "dma-buf" | "opaque win32"
[[nodiscard]] std::string_view handleKindName(HandleKind kind) noexcept;

enum class InteropLevel : std::uint8_t { SharedBuffer, SharedSemaphore, FramesInFlight };

struct LevelAvailability {
    bool available{false};
    std::string reason;  // empty when available: "different GPUs", "unsupported",
                         // "setup failed: …", "check failed: …", "timeout", "failed: …"
};

struct InteropAvailability {
    LevelAvailability buffer;
    LevelAvailability semaphore;
    LevelAvailability pipeline;  // available when buffer and semaphore are
    std::string bufferVia;       // handleKindName() of the kind whose buffer check passed
};

// Startup options; nullopt / Auto leave the decision to the self-checks and the checkboxes.
struct FramePathOptions {
    enum class PathOpt : std::uint8_t { Auto, Cpu, Gpu };
    enum class SyncOpt : std::uint8_t { Auto, Cpu, Semaphore };
    PathOpt path{PathOpt::Auto};
    SyncOpt sync{SyncOpt::Auto};
    std::optional<std::uint32_t> framesInFlight;  // 1 forces one, 2 requires two
};

// The three checkboxes.
struct InteropUserState {
    bool buffer{true};
    bool semaphore{true};
    bool pipeline{false};

    [[nodiscard]] bool operator==(const InteropUserState&) const noexcept = default;
};

// The effective configuration with the reason for every level that is off.
struct FrameConfiguration {
    bool onGpu{false};
    bool gpuSync{false};
    std::uint32_t framesInFlight{1};
    std::string pathReason;      // empty when onGpu
    std::string syncReason;      // empty when gpuSync
    std::string pipelineReason;  // empty when framesInFlight == 2

    [[nodiscard]] bool operator==(const FrameConfiguration&) const = default;
};

// Reason precedence for a level that is off: forced by option, different GPUs, the lower level
// missing, unavailable (self-check reason), turned off by the user.
[[nodiscard]] FrameConfiguration decideFramePath(bool sameGpu, const InteropAvailability& avail,
                                                 const InteropUserState& user,
                                                 const FramePathOptions& options);

// The startup error when an option required a level the configuration does not have.
[[nodiscard]] std::optional<std::string> requiredLevelMissing(const FramePathOptions& options,
                                                              const FrameConfiguration& config);

// `--frame-path auto|cpu|gpu`, `--frame-sync auto|cpu|semaphore`, `--frames-in-flight 1|2`
// (empty strings keep the defaults). Error text names the offending option.
[[nodiscard]] std::expected<FramePathOptions, std::string>
parseFramePathOptions(std::string_view path, std::string_view sync,
                      std::string_view framesInFlight);

// Initial checkbox state implied by the options (required levels on, forced-off levels off).
[[nodiscard]] InteropUserState initialUserState(const FramePathOptions& options);

// "GPU, sync semaphore, frames in flight 1" / "CPU (different GPUs), …" for logs.
[[nodiscard]] std::string describe(const FrameConfiguration& config);

inline constexpr std::string_view kReasonForcedByOption = "forced by option";
inline constexpr std::string_view kReasonDifferentGpus = "different GPUs";
inline constexpr std::string_view kReasonTurnedOff = "turned off";
inline constexpr std::string_view kReasonNeedsBuffer = "needs shared frame buffer";
inline constexpr std::string_view kReasonNeedsSemaphore = "needs shared semaphore";

}  // namespace rtx::render
