#pragma once

// Internal header of the HIPRT backend: the only place that includes HIP / HIPRT / Orochi.
// Never included from outside src/render/hiprt (constitution, Principle II).

#include "core/error.hpp"

#include <Orochi/Orochi.h>
#include <hiprt/hiprt.h>

#include <expected>
#include <string>
#include <string_view>

namespace rtx::render::hiprt {

[[nodiscard]] inline std::string hipErrorText(oroError_t error) {
    const char* name = oroGetErrorName(error);
    return name != nullptr ? std::string{name} : std::to_string(static_cast<int>(error));
}

[[nodiscard]] inline std::unexpected<core::Error> hipError(std::string_view what,
                                                           oroError_t error) {
    return core::makeError(core::ErrorCode::Hip,
                           std::string{what} + " failed: " + hipErrorText(error));
}

[[nodiscard]] inline std::unexpected<core::Error> hiprtError(std::string_view what,
                                                             ::hiprtError error) {
    return core::makeError(core::ErrorCode::Hip, std::string{what} + " failed: hiprt error " +
                                                     std::to_string(static_cast<int>(error)));
}

}  // namespace rtx::render::hiprt

// Return the error from the enclosing std::expected function when a HIP / HIPRT call fails.
#define RTX_HIP_TRY(expr, what)                                                                    \
    do {                                                                                           \
        if (const oroError_t rtxHipResult = (expr); rtxHipResult != oroSuccess) {                  \
            return ::rtx::render::hiprt::hipError((what), rtxHipResult);                           \
        }                                                                                          \
    } while (false)

#define RTX_HIPRT_TRY(expr, what)                                                                  \
    do {                                                                                           \
        if (const ::hiprtError rtxHiprtResult = (expr); rtxHiprtResult != hiprtSuccess) {          \
            return ::rtx::render::hiprt::hiprtError((what), rtxHiprtResult);                       \
        }                                                                                          \
    } while (false)

// Propagate the error of a std::expected<void, core::Error> expression.
#define RTX_EXPECT_TRY(expr)                                                                       \
    do {                                                                                           \
        if (auto rtxExpected = (expr); !rtxExpected) {                                             \
            return std::unexpected(std::move(rtxExpected.error()));                                \
        }                                                                                          \
    } while (false)
