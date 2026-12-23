#include "core/sha256.hpp"

#include <algorithm>
#include <bit>
#include <format>
#include <fstream>
#include <vector>

namespace rtx::core {

namespace {

constexpr std::array<std::uint32_t, 64> kRound = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

constexpr std::size_t kChunk = std::size_t{4} * 1024 * 1024;

}  // namespace

void Sha256::block(const std::byte* data) {
    std::array<std::uint32_t, 64> w{};
    for (std::size_t i = 0; i < 16; ++i) {
        for (std::size_t b = 0; b < 4; ++b) {
            w[i] = (w[i] << 8U) | std::to_integer<std::uint32_t>(data[(i * 4) + b]);
        }
    }
    for (std::size_t i = 16; i < 64; ++i) {
        const std::uint32_t s0 =
            std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3U);
        const std::uint32_t s1 =
            std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10U);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    auto [a, b, c, d, e, f, g, h] = state_;
    for (std::size_t i = 0; i < 64; ++i) {
        const std::uint32_t s1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
        const std::uint32_t t1 = h + s1 + ((e & f) ^ (~e & g)) + kRound[i] + w[i];
        const std::uint32_t s0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
        const std::uint32_t t2 = s0 + ((a & b) ^ (a & c) ^ (b & c));
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    const std::array added{a, b, c, d, e, f, g, h};
    for (std::size_t i = 0; i < state_.size(); ++i) {
        state_[i] += added[i];
    }
}

void Sha256::update(std::span<const std::byte> data) {
    total_ += data.size();
    while (!data.empty()) {
        if (pendingSize_ == 0 && data.size() >= pending_.size()) {
            block(data.data());
            data = data.subspan(pending_.size());
            continue;
        }
        const std::size_t part = std::min(data.size(), pending_.size() - pendingSize_);
        std::ranges::copy(data.first(part),
                          pending_.begin() + static_cast<std::ptrdiff_t>(pendingSize_));
        pendingSize_ += part;
        data = data.subspan(part);
        if (pendingSize_ == pending_.size()) {
            block(pending_.data());
            pendingSize_ = 0;
        }
    }
}

std::string Sha256::finish() {
    const std::uint64_t bits = total_ * 8;
    constexpr std::array kEnd{std::byte{0x80}};
    constexpr std::array kZero{std::byte{0}};
    update(kEnd);
    while (pendingSize_ != 56) {
        update(kZero);
    }
    std::array<std::byte, 8> length{};
    for (std::size_t i = 0; i < length.size(); ++i) {
        length[i] = static_cast<std::byte>((bits >> (56 - (8 * i))) & 0xFFU);
    }
    update(length);
    std::string text;
    for (const std::uint32_t word : state_) {
        text += std::format("{:08x}", word);
    }
    return text;
}

std::expected<std::string, Error> sha256OfFile(const std::filesystem::path& file,
                                               const std::stop_token& stop) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return makeError(ErrorCode::FileRead, std::format("Cannot read {}", file.string()));
    }
    Sha256 hash;
    std::vector<char> buffer(kChunk);
    while (in && !stop.stop_requested()) {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        hash.update(std::as_bytes(std::span{buffer}.first(static_cast<std::size_t>(in.gcount()))));
    }
    if (!in.eof()) {
        return makeError(ErrorCode::FileRead, std::format("Cannot read all of {}", file.string()));
    }
    return hash.finish();
}

}  // namespace rtx::core
