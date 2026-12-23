#include "speech/audio_clip.hpp"

#include <algorithm>
#include <cmath>

namespace rtx::speech {

namespace {

constexpr std::size_t kWindow = kSampleRate / 10;
constexpr double kMinLoudSeconds = 0.2;
// Levels are root mean squares of one window.
constexpr float kMinSpeechLevel = 0.002F;
constexpr float kSpeechToBackground = 2.5F;
// Speech without a pause must not be taken for the background.
constexpr float kMaxBackground = 0.005F;

}  // namespace

float peakLevel(std::span<const float> samples) noexcept {
    float peak = 0.0F;
    for (const float s : samples) {
        peak = std::max(peak, std::abs(s));
    }
    return peak;
}

double loudSeconds(std::span<const float> samples) {
    std::vector<float> levels;
    for (; samples.size() >= kWindow; samples = samples.subspan(kWindow)) {
        float sum = 0.0F;
        for (const float s : samples.first(kWindow)) {
            sum += s * s;
        }
        levels.push_back(std::sqrt(sum / static_cast<float>(kWindow)));
    }
    if (levels.empty()) {
        return 0.0;
    }
    std::ranges::sort(levels);
    const float background = std::min(levels[levels.size() / 10], kMaxBackground);
    const float limit = std::max(kMinSpeechLevel, background * kSpeechToBackground);
    const auto loud = std::ranges::count_if(levels, [limit](float level) { return level > limit; });
    return static_cast<double>(loud) * kWindow / kSampleRate;
}

ClipVerdict judgeClip(const AudioClip& clip) {
    if (clip.seconds() < kMinClipSeconds) {
        return ClipVerdict::TooShort;
    }
    return loudSeconds(clip.samples) < kMinLoudSeconds ? ClipVerdict::Silent : ClipVerdict::Usable;
}

}  // namespace rtx::speech
