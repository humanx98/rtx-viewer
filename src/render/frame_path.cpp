#include "render/frame_path.hpp"

#include <array>
#include <format>

namespace rtx::render {

std::span<const HandleKind> platformHandleKinds() noexcept {
#ifdef _WIN32
    static constexpr std::array kKinds = {HandleKind::OpaqueWin32};
#else
    static constexpr std::array kKinds = {HandleKind::OpaqueFd, HandleKind::DmaBuf};
#endif
    return kKinds;
}

std::string_view handleKindName(HandleKind kind) noexcept {
    switch (kind) {
    case HandleKind::OpaqueFd:
        return "opaque fd";
    case HandleKind::DmaBuf:
        return "dma-buf";
    case HandleKind::OpaqueWin32:
        return "opaque win32";
    }
    return "unknown";
}

FrameConfiguration decideFramePath(bool sameGpu, const InteropAvailability& avail,
                                   const InteropUserState& user, const FramePathOptions& options) {
    using PathOpt = FramePathOptions::PathOpt;
    using SyncOpt = FramePathOptions::SyncOpt;
    FrameConfiguration config;

    if (options.path == PathOpt::Cpu) {
        config.pathReason = kReasonForcedByOption;
    } else if (!sameGpu) {
        config.pathReason = kReasonDifferentGpus;
    } else if (!avail.buffer.available) {
        config.pathReason = avail.buffer.reason.empty() ? "unavailable" : avail.buffer.reason;
    } else if (!user.buffer) {
        config.pathReason = kReasonTurnedOff;
    } else {
        config.onGpu = true;
    }

    if (!config.onGpu) {
        config.syncReason = kReasonNeedsBuffer;
    } else if (options.sync == SyncOpt::Cpu) {
        config.syncReason = kReasonForcedByOption;
    } else if (!avail.semaphore.available) {
        config.syncReason = avail.semaphore.reason.empty() ? "unavailable" : avail.semaphore.reason;
    } else if (!user.semaphore) {
        config.syncReason = kReasonTurnedOff;
    } else {
        config.gpuSync = true;
    }

    if (!config.gpuSync) {
        config.pipelineReason = kReasonNeedsSemaphore;
    } else if (options.framesInFlight == 1U) {
        config.pipelineReason = kReasonForcedByOption;
    } else if (!avail.pipeline.available) {
        config.pipelineReason =
            avail.pipeline.reason.empty() ? "unavailable" : avail.pipeline.reason;
    } else if (!user.pipeline) {
        config.pipelineReason = kReasonTurnedOff;
    } else {
        config.framesInFlight = 2;
    }
    return config;
}

std::optional<std::string> requiredLevelMissing(const FramePathOptions& options,
                                                const FrameConfiguration& config) {
    if (options.path == FramePathOptions::PathOpt::Gpu && !config.onGpu) {
        return std::format("--frame-path gpu requested but {}", config.pathReason);
    }
    if (options.sync == FramePathOptions::SyncOpt::Semaphore && !config.gpuSync) {
        return std::format("--frame-sync semaphore requested but {}", config.syncReason);
    }
    if (options.framesInFlight == 2U && config.framesInFlight != 2) {
        return std::format("--frames-in-flight 2 requested but {}", config.pipelineReason);
    }
    return std::nullopt;
}

std::expected<FramePathOptions, std::string>
parseFramePathOptions(std::string_view path, std::string_view sync,
                      std::string_view framesInFlight) {
    FramePathOptions options;
    if (path == "cpu") {
        options.path = FramePathOptions::PathOpt::Cpu;
    } else if (path == "gpu") {
        options.path = FramePathOptions::PathOpt::Gpu;
    } else if (!path.empty() && path != "auto") {
        return std::unexpected(
            std::format("--frame-path: expected auto, cpu or gpu, got '{}'", path));
    }
    if (sync == "cpu") {
        options.sync = FramePathOptions::SyncOpt::Cpu;
    } else if (sync == "semaphore") {
        options.sync = FramePathOptions::SyncOpt::Semaphore;
    } else if (!sync.empty() && sync != "auto") {
        return std::unexpected(
            std::format("--frame-sync: expected auto, cpu or semaphore, got '{}'", sync));
    }
    if (framesInFlight == "1") {
        options.framesInFlight = 1;
    } else if (framesInFlight == "2") {
        options.framesInFlight = 2;
    } else if (!framesInFlight.empty()) {
        return std::unexpected(
            std::format("--frames-in-flight: expected 1 or 2, got '{}'", framesInFlight));
    }
    return options;
}

InteropUserState initialUserState(const FramePathOptions& options) {
    InteropUserState state;
    state.buffer = options.path != FramePathOptions::PathOpt::Cpu;
    state.semaphore = options.sync != FramePathOptions::SyncOpt::Cpu;
    state.pipeline = options.framesInFlight == 2U;
    return state;
}

std::string describe(const FrameConfiguration& config) {
    std::string text = config.onGpu ? "GPU" : std::format("CPU ({})", config.pathReason);
    text += config.gpuSync ? ", sync semaphore"
                           : std::format(", sync CPU wait ({})", config.syncReason);
    text += std::format(", frames in flight {}", config.framesInFlight);
    if (config.framesInFlight != 2 && config.gpuSync) {
        text += std::format(" ({})", config.pipelineReason);
    }
    return text;
}

}  // namespace rtx::render
