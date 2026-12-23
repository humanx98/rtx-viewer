#pragma once

#include "core/error.hpp"
#include "speech/audio_clip.hpp"
#include "speech/voice_recorder.hpp"

#include <expected>
#include <filesystem>
#include <memory>

namespace rtx::speech {

[[nodiscard]] std::unique_ptr<VoiceRecorder> createMicrophone();

// Reads a WAV, FLAC or MP3 file as if it had been recorded (scripted checks).
[[nodiscard]] std::expected<AudioClip, core::Error>
loadAudioFile(const std::filesystem::path& path);

}  // namespace rtx::speech
