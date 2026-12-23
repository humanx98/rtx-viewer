#include "scene/transform.hpp"

#include <cmath>
#include <limits>

namespace rtx::scene {

namespace {

// A matrix is free of skew when each column matches the split values this closely.
constexpr double kSkewTolerance = 1.0e-4;
// Angles of a matrix that was given with about six digits.
constexpr double kMatrixAngleSnap = 1.0e-3;
constexpr double kGimbalLock = 1.0e-6;

struct SinCos {
    double sin;
    double cos;
};

// Exact at multiples of 90 degrees, so that such rotations give matrices without tiny remainders.
[[nodiscard]] SinCos sinCosDegrees(double degrees) {
    const double reduced = std::remainder(degrees, 360.0);  // [-180, 180]
    if (reduced == 0.0) {
        return {.sin = 0.0, .cos = 1.0};
    }
    if (std::abs(reduced) == 90.0) {
        return {.sin = std::copysign(1.0, reduced), .cos = 0.0};
    }
    if (std::abs(reduced) == 180.0) {
        return {.sin = 0.0, .cos = -1.0};
    }
    const double radians = glm::radians(reduced);
    return {.sin = std::sin(radians), .cos = std::cos(radians)};
}

[[nodiscard]] double absoluteSum(const glm::dvec3& v) {
    return std::abs(v.x) + std::abs(v.y) + std::abs(v.z);
}

[[nodiscard]] double wrapped(double degrees) {
    return std::remainder(degrees, 360.0);
}

[[nodiscard]] double normalizationScale(const Aabb& bounds) {
    const double largest = bounds.largestExtent();
    return largest > 0.0 ? 2.0 / largest : 1.0;
}

[[nodiscard]] glm::dvec3 centerInScene(const glm::mat4& placement, const Aabb& meshBounds) {
    return {glm::dmat4{placement} * glm::dvec4{glm::dvec3{meshBounds.center()}, 1.0}};
}

// `linear` maps mesh coordinates to the scene; the centre of the mesh goes to `position`.
[[nodiscard]] glm::mat4 placementAround(const glm::dmat3& linear, const glm::dvec3& position,
                                        const Aabb& meshBounds) {
    glm::dmat4 result{linear};
    result[3] = glm::dvec4{position - (linear * glm::dvec3{meshBounds.center()}), 1.0};
    return glm::mat4{result};
}

}  // namespace

glm::dmat3 rotationMatrix(const glm::vec3& degrees) {
    const SinCos x = sinCosDegrees(degrees.x);
    const SinCos y = sinCosDegrees(degrees.y);
    const SinCos z = sinCosDegrees(degrees.z);
    // Columns of Rz * Ry * Rx.
    return {
        glm::dvec3{z.cos * y.cos, z.sin * y.cos, -y.sin},
        glm::dvec3{(z.cos * y.sin * x.sin) - (z.sin * x.cos),
                   (z.sin * y.sin * x.sin) + (z.cos * x.cos), y.cos * x.sin},
        glm::dvec3{(z.cos * y.sin * x.cos) + (z.sin * x.sin),
                   (z.sin * y.sin * x.cos) - (z.cos * x.sin), y.cos * x.cos},
    };
}

glm::vec3 rotationAngles(const glm::dmat3& r, double snap) {
    // r[column][row] of Rz * Ry * Rx, see rotationMatrix().
    const double cosY = std::hypot(r[0][0], r[0][1]);
    glm::dvec3 angles{0.0};
    angles.y = glm::degrees(std::atan2(-r[0][2], cosY));
    if (cosY > kGimbalLock) {
        angles.x = glm::degrees(std::atan2(r[1][2], r[2][2]));
        angles.z = glm::degrees(std::atan2(r[0][1], r[0][0]));
        const glm::dvec3 other{wrapped(angles.x + 180.0), wrapped(180.0 - angles.y),
                               wrapped(angles.z + 180.0)};
        if (absoluteSum(other) < absoluteSum(angles) - 1.0e-6) {
            angles = other;
        }
    } else {
        angles.x = glm::degrees(std::atan2(-r[2][1], r[1][1]));
    }
    for (int i = 0; i < 3; ++i) {
        const double whole = std::round(angles[i]);
        if (std::abs(angles[i] - whole) <= snap) {
            angles[i] = whole + 0.0;  // never -0
        }
    }
    return glm::vec3{angles};
}

glm::mat4 placementMatrix(const Transform& transform, const Aabb& meshBounds) {
    const double unit = normalizationScale(meshBounds);
    glm::dmat3 linear = rotationMatrix(transform.rotation);
    for (int i = 0; i < 3; ++i) {
        linear[i] *= static_cast<double>(transform.scale[i]) * unit;
    }
    return placementAround(linear, glm::dvec3{transform.position}, meshBounds);
}

SplitPlacement splitPlacement(const glm::mat4& placement, const Aabb& meshBounds) {
    const glm::dmat3 linear = glm::dmat3{placement} / normalizationScale(meshBounds);
    glm::dvec3 scale{glm::length(linear[0]), glm::length(linear[1]), glm::length(linear[2])};
    if (glm::determinant(linear) < 0.0) {
        scale.x = -scale.x;  // mirrored
    }
    glm::dmat3 rotation{1.0};
    rotation[0] = linear[0] / scale.x;
    rotation[1] = glm::normalize(linear[1] - (rotation[0] * glm::dot(rotation[0], linear[1])));
    rotation[2] = glm::cross(rotation[0], rotation[1]);

    SplitPlacement result;
    for (int i = 0; i < 3; ++i) {
        if (glm::length((linear[i] / scale[i]) - rotation[i]) > kSkewTolerance) {
            result.exact = false;
        }
    }
    result.transform = {.position = glm::vec3{centerInScene(placement, meshBounds)},
                        .rotation = rotationAngles(rotation, kMatrixAngleSnap),
                        .scale = glm::vec3{scale}};
    return result;
}

glm::mat4 rotatedPlacement(const glm::mat4& placement, const glm::vec3& degrees,
                           const Aabb& meshBounds) {
    return placementAround(rotationMatrix(degrees) * glm::dmat3{placement},
                           centerInScene(placement, meshBounds), meshBounds);
}

glm::mat4 scaledPlacement(const glm::mat4& placement, const glm::vec3& factors,
                          const Aabb& meshBounds) {
    glm::dmat3 linear{placement};
    for (int i = 0; i < 3; ++i) {
        linear[i] *= static_cast<double>(factors[i]);
    }
    return placementAround(linear, centerInScene(placement, meshBounds), meshBounds);
}

Aabb transformedBounds(const Mesh& mesh, const glm::mat4& placement) {
    if (mesh.indices.empty()) {
        return Aabb{};
    }
    constexpr float kInf = std::numeric_limits<float>::infinity();
    Aabb box{.min = glm::vec3{kInf}, .max = glm::vec3{-kInf}};
    for (const std::uint32_t index : mesh.indices) {
        const glm::vec3 p{placement * glm::vec4{mesh.positions[index], 1.0F}};
        box.min = glm::min(box.min, p);
        box.max = glm::max(box.max, p);
    }
    return box;
}

}  // namespace rtx::scene
