#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace rtx::speech {

inline constexpr std::uint32_t kSampleRate = 16000;  // what the recogniser expects
inline constexpr double kMinClipSeconds = 0.3;
inline constexpr double kMaxClipSeconds = 120.0;

// One recording: mono samples in [-1, 1] at kSampleRate.
struct AudioClip {
    std::vector<float> samples;

    [[nodiscard]] double seconds() const noexcept {
        return static_cast<double>(samples.size()) / kSampleRate;
    }
};

enum class ClipVerdict : std::uint8_t { Usable, TooShort, Silent };

// Largest absolute sample value; 0 for no samples.
[[nodiscard]] float peakLevel(std::span<const float> samples) noexcept;

// Length of the parts that are clearly louder than the background of the recording. A single click,
// such as the one of the mouse button, does not count for more than 0.1 s.
[[nodiscard]] double loudSeconds(std::span<const float> samples);

// Decides whether a recording is worth recognising (spec FR-009). The recogniser invents text for
// silence and noise, so such clips must not reach it.
[[nodiscard]] ClipVerdict judgeClip(const AudioClip& clip);

}  // namespace rtx::speech
