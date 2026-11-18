// Shared declarations for every Vulkan backend that renders normals (RT pipeline shaders and
// the ray query compute shader).
//
// Resource rule: every buffer is reached through a buffer device address; the TLAS through
// its device address. The only descriptor is this uniform buffer (set 0, binding 0). The C++
// mirror is RtFrameUniforms in src/render/vulkan_common/frame_targets.hpp.

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

layout(set = 0, binding = 0, std140) uniform RtFrameUniforms {
    mat4 viewInverse;
    mat4 projInverse;
    uint64_t tlasAddress;
    uint64_t outputAddress;
    uint64_t objectsAddress;
    uvec2 extent;
    vec4 backgroundColor;
}
u;

// Output frame: RGBA32F texels, row-major, top row first.
layout(buffer_reference, std430) buffer OutputTexels {
    vec4 texels[];
};

// Vertex positions as loaded from the file: three floats per vertex (12-byte stride).
layout(buffer_reference, std430) buffer Positions {
    float f[];
};

// Triangle list indices.
layout(buffer_reference, std430) buffer Indices {
    uint i[];
};

struct ObjectGeometry {
    uint64_t vertexAddress;
    uint64_t indexAddress;
};

layout(buffer_reference, std430) buffer ObjectTable {
    ObjectGeometry objects[];
};

// Primary ray through the center of `pixel` for a launch of `size` pixels. The projection
// carries the Vulkan Y flip, so NDC y = -1 is the top row.
void primaryRay(uvec2 pixel, uvec2 size, out vec3 origin, out vec3 direction) {
    const vec2 ndc = ((vec2(pixel) + 0.5) / vec2(size)) * 2.0 - 1.0;
    const vec4 o = u.viewInverse * vec4(0.0, 0.0, 0.0, 1.0);
    const vec4 target = u.projInverse * vec4(ndc.x, ndc.y, 1.0, 1.0);
    const vec4 d = u.viewInverse * vec4(normalize(target.xyz / target.w), 0.0);
    origin = o.xyz;
    direction = d.xyz;
}

vec3 vertexPosition(Positions positions, uint index) {
    return vec3(positions.f[3 * index], positions.f[3 * index + 1], positions.f[3 * index + 2]);
}

// Flat world-space normal of triangle `primitive` of object `objectIndex`, transformed with the
// inverse-transpose of the instance transform. Never flipped toward the ray.
vec3 flatWorldNormal(uint objectIndex, uint primitive, mat4x3 worldToObject) {
    const ObjectGeometry geometry = ObjectTable(u.objectsAddress).objects[objectIndex];
    Indices indices = Indices(geometry.indexAddress);
    Positions positions = Positions(geometry.vertexAddress);
    const uint base = 3 * primitive;
    const vec3 p0 = vertexPosition(positions, indices.i[base + 0]);
    const vec3 p1 = vertexPosition(positions, indices.i[base + 1]);
    const vec3 p2 = vertexPosition(positions, indices.i[base + 2]);
    return normalize(cross(p1 - p0, p2 - p0) * mat3(worldToObject));
}
