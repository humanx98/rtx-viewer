#pragma once

#include "speech/transcriber.hpp"

#include <memory>

namespace rtx::speech {

// Recognition with whisper.cpp on a GPU (Vulkan) or the CPU. Nothing is allocated on a GPU, and no
// second Vulkan instance is created, before the first prepare() or transcribe().
[[nodiscard]] std::unique_ptr<Transcriber> createWhisperTranscriber();

}  // namespace rtx::speech
