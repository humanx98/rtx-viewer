// Shared declarations for the "normals" ray tracing pipeline (raygen, closest hit, miss).
//
// Resource rule: every buffer is reached through a buffer device address; the TLAS through
// its device address. The only descriptor is this uniform buffer (set 0, binding 0).

#extension GL_EXT_ray_tracing : require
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

struct RayPayload {
    vec4 color;
};
