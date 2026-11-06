#version 460
#extension GL_GOOGLE_include_directive : require
#include "rt_common.glsl"

layout(location = 0) rayPayloadInEXT RayPayload payload;

vec3 position(Positions positions, uint index) {
    return vec3(positions.f[3 * index], positions.f[3 * index + 1], positions.f[3 * index + 2]);
}

void main() {
    const ObjectGeometry geometry =
        ObjectTable(u.objectsAddress).objects[gl_InstanceCustomIndexEXT];
    Indices indices = Indices(geometry.indexAddress);
    Positions positions = Positions(geometry.vertexAddress);

    const uint base = 3 * uint(gl_PrimitiveID);
    const vec3 p0 = position(positions, indices.i[base + 0]);
    const vec3 p1 = position(positions, indices.i[base + 1]);
    const vec3 p2 = position(positions, indices.i[base + 2]);

    // Flat geometric normal from the winding order, transformed to world space with the
    // inverse-transpose of the instance transform. Never flipped toward the ray.
    vec3 n = cross(p1 - p0, p2 - p0);
    n = normalize(n * mat3(gl_WorldToObjectEXT));

    payload.color = vec4(n * 0.5 + 0.5, 1.0);
}
