#pragma once

#include "language/language_model.hpp"

#include <chrono>
#include <memory>

namespace rtx::language {

struct LlamaServerTimes {
    std::chrono::seconds unused{300};   // then the process ends
    std::chrono::seconds loading{180};  // longest time
    std::chrono::seconds answer{60};
};

// The model in a process of its own: `llama-server` of llama.cpp, on 127.0.0.1 only
// (specs/011-language-model/contracts/llama-server.md).
[[nodiscard]] std::unique_ptr<LanguageModel> createLlamaServer(LlamaServerTimes times);

}  // namespace rtx::language
