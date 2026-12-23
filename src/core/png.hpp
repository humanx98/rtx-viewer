#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace rtx::core {

// A PNG file with 8 bits for each of R, G and B. `rgb` has width * height * 3 bytes, the top row
// first. Compression is simple and fast: smooth areas become small, noise does not.
[[nodiscard]] std::string encodePng(std::uint32_t width, std::uint32_t height,
                                    std::span<const std::uint8_t> rgb);

}  // namespace rtx::core
