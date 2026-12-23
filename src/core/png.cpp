#include "core/png.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <string_view>
#include <vector>

namespace rtx::core {

namespace {

constexpr std::size_t kPixel = 3;  // bytes

void appendNumber(std::string& out, std::uint32_t value) {  // big endian
    for (int shift = 24; shift >= 0; shift -= 8) {
        out += static_cast<char>((value >> static_cast<unsigned>(shift)) & 0xFFU);
    }
}

[[nodiscard]] std::uint32_t crc32(std::string_view bytes) {
    static constexpr auto kTable = [] {
        std::array<std::uint32_t, 256> table{};
        for (std::uint32_t i = 0; i < table.size(); ++i) {
            std::uint32_t value = i;
            for (int bit = 0; bit < 8; ++bit) {
                value = (value >> 1U) ^ ((value & 1U) != 0 ? 0xEDB88320U : 0U);
            }
            table[i] = value;
        }
        return table;
    }();
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const char c : bytes) {
        crc = (crc >> 8U) ^ kTable[(crc ^ static_cast<unsigned char>(c)) & 0xFFU];
    }
    return ~crc;
}

[[nodiscard]] std::uint32_t adler32(std::span<const std::uint8_t> bytes) {
    std::uint32_t a = 1;
    std::uint32_t b = 0;
    for (const std::uint8_t byte : bytes) {
        a = (a + byte) % 65521U;
        b = (b + a) % 65521U;
    }
    return (b << 16U) | a;
}

void appendChunk(std::string& out, std::string_view type, std::string_view data) {
    appendNumber(out, static_cast<std::uint32_t>(data.size()));
    const std::size_t start = out.size();
    out += type;
    out += data;
    appendNumber(out, crc32(std::string_view{out}.substr(start)));
}

// Deflate (RFC 1951) with the fixed Huffman codes.
class Deflate {
public:
    [[nodiscard]] std::string run(std::span<const std::uint8_t> data) {
        bits(1, 1);  // the last block
        bits(1, 2);  // fixed codes
        // The last place where three bytes with this hash were.
        std::vector<std::size_t> last(std::size_t{1} << kHashBits, kNowhere);
        std::size_t at = 0;
        while (at < data.size()) {
            std::size_t length = 0;
            std::size_t distance = 0;
            if (at + kShortest <= data.size()) {
                std::size_t& candidate = last[hash(data.subspan(at))];
                if (candidate != kNowhere && at - candidate <= kFarthest) {
                    distance = at - candidate;
                    length = common(data, candidate, at);
                }
                candidate = at;
            }
            if (length < kShortest) {
                literal(data[at]);
                ++at;
                continue;
            }
            match(length, distance);
            at += length;
        }
        literal(kEnd);
        if (count_ > 0) {
            out_ += static_cast<char>(buffer_);
        }
        return std::move(out_);
    }

private:
    static constexpr std::size_t kNowhere = std::numeric_limits<std::size_t>::max();
    static constexpr std::size_t kShortest = 3;
    static constexpr std::size_t kLongest = 258;
    static constexpr std::size_t kFarthest = 32768;
    static constexpr unsigned kHashBits = 15;
    static constexpr unsigned kEnd = 256;

    [[nodiscard]] static std::size_t hash(std::span<const std::uint8_t> data) {
        const std::uint32_t key = data[0] | (static_cast<std::uint32_t>(data[1]) << 8U) |
                                  (static_cast<std::uint32_t>(data[2]) << 16U);
        return (key * 2654435761U) >> (32U - kHashBits);
    }
    [[nodiscard]] static std::size_t common(std::span<const std::uint8_t> data, std::size_t a,
                                            std::size_t b) {
        const std::size_t limit = std::min(kLongest, data.size() - b);
        std::size_t length = 0;
        while (length < limit && data[a + length] == data[b + length]) {
            ++length;
        }
        return length;
    }

    void bits(std::uint32_t value, unsigned count) {  // the lowest bit first
        buffer_ |= value << count_;
        count_ += count;
        while (count_ >= 8) {
            out_ += static_cast<char>(buffer_ & 0xFFU);
            buffer_ >>= 8U;
            count_ -= 8;
        }
    }
    void code(std::uint32_t value, unsigned count) {  // Huffman codes: the highest bit first
        for (unsigned i = count; i-- > 0;) {
            bits((value >> i) & 1U, 1);
        }
    }
    void literal(unsigned symbol) {
        if (symbol < 144) {
            code(0x30U + symbol, 8);
        } else if (symbol < 256) {
            code(0x190U + symbol - 144, 9);
        } else if (symbol < 280) {
            code(symbol - 256, 7);
        } else {
            code(0xC0U + symbol - 280, 8);
        }
    }
    void match(std::size_t length, std::size_t distance) {
        static constexpr std::array<std::uint16_t, 29> kLengths = {
            3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
            31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static constexpr std::array<std::uint16_t, 30> kDistances = {
            1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
            193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        const auto indexOf = [](const auto& starts, std::size_t value) {
            return static_cast<unsigned>(std::ranges::upper_bound(starts, value) - starts.begin()) -
                   1U;
        };
        const unsigned l = indexOf(kLengths, length);
        literal(257 + l);
        // The extra bits follow from the table: 0 for the first ones, then one more every four.
        bits(static_cast<std::uint32_t>(length - kLengths[l]), l < 8 || l == 28 ? 0 : (l / 4) - 1);
        const unsigned d = indexOf(kDistances, distance);
        code(d, 5);
        bits(static_cast<std::uint32_t>(distance - kDistances[d]), d < 4 ? 0 : (d / 2) - 1);
    }

    std::string out_;
    std::uint32_t buffer_{0};
    unsigned count_{0};
};

[[nodiscard]] int paeth(int left, int up, int corner) {
    const int guess = left + up - corner;
    const int dl = std::abs(guess - left);
    const int du = std::abs(guess - up);
    const int dc = std::abs(guess - corner);
    if (dl <= du && dl <= dc) {
        return left;
    }
    return du <= dc ? up : corner;
}

// Each row as differences to its neighbours, with the filter that leaves the smallest ones.
[[nodiscard]] std::vector<std::uint8_t> filterRows(std::size_t stride,
                                                   std::span<const std::uint8_t> rgb) {
    static constexpr std::array<std::uint8_t, 4> kFilters = {0, 1, 2, 4};  // none, sub, up, paeth
    std::vector<std::uint8_t> result;
    result.reserve(rgb.size() + (rgb.size() / stride));
    std::vector<std::uint8_t> trial(stride);
    std::vector<std::uint8_t> best(stride);
    for (std::size_t row = 0; row < rgb.size(); row += stride) {
        long smallest = std::numeric_limits<long>::max();
        std::uint8_t chosen = 0;
        for (const std::uint8_t filter : kFilters) {
            long sum = 0;
            for (std::size_t i = 0; i < stride; ++i) {
                const std::size_t at = row + i;
                const int left = i >= kPixel ? rgb[at - kPixel] : 0;
                const int up = row > 0 ? rgb[at - stride] : 0;
                const int corner = i >= kPixel && row > 0 ? rgb[at - stride - kPixel] : 0;
                int expected = 0;
                switch (filter) {
                case 1:
                    expected = left;
                    break;
                case 2:
                    expected = up;
                    break;
                case 4:
                    expected = paeth(left, up, corner);
                    break;
                default:
                    break;
                }
                trial[i] = static_cast<std::uint8_t>(rgb[at] - expected);
                sum += trial[i] < 128 ? trial[i] : 256 - trial[i];
            }
            if (sum < smallest) {
                smallest = sum;
                chosen = filter;
                best.swap(trial);
            }
        }
        result.push_back(chosen);
        result.insert(result.end(), best.begin(), best.end());
    }
    return result;
}

}  // namespace

std::string encodePng(std::uint32_t width, std::uint32_t height,
                      std::span<const std::uint8_t> rgb) {
    std::string header;
    appendNumber(header, width);
    appendNumber(header, height);
    header += std::string_view{"\x08\x02\x00\x00\x00", 5};  // 8 bits, RGB, no options

    const auto rows = filterRows(static_cast<std::size_t>(width) * kPixel, rgb);
    std::string data = "\x78\x01";  // zlib, fastest
    data += Deflate{}.run(rows);
    appendNumber(data, adler32(rows));

    std::string file = "\x89PNG\r\n\x1A\n";
    appendChunk(file, "IHDR", header);
    appendChunk(file, "IDAT", data);
    appendChunk(file, "IEND", {});
    return file;
}

}  // namespace rtx::core
