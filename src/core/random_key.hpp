#pragma once

#include <format>
#include <random>
#include <string>

namespace rtx::core {

// 128 random bits as text, so that no other program or web page can use a server of the viewer.
[[nodiscard]] inline std::string randomKey() {
    std::random_device random;
    return std::format("{:08x}{:08x}{:08x}{:08x}", random(), random(), random(), random());
}

}  // namespace rtx::core
