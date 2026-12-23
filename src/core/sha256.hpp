#pragma once

#include "core/error.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <stop_token>
#include <string>

namespace rtx::core {

// SHA-256 (FIPS 180-4), to check downloaded files.
class Sha256 {
public:
    void update(std::span<const std::byte> data);
    // 64 lowercase hexadecimal digits. The object cannot be used afterwards.
    [[nodiscard]] std::string finish();

private:
    void block(const std::byte* data);

    std::array<std::uint32_t, 8> state_{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::array<std::byte, 64> pending_{};
    std::size_t pendingSize_{0};
    std::uint64_t total_{0};
};

// Reads the whole file. An error also when it is stopped.
[[nodiscard]] std::expected<std::string, Error> sha256OfFile(const std::filesystem::path& file,
                                                             const std::stop_token& stop);

}  // namespace rtx::core
