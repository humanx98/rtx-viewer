#version 460
#extension GL_GOOGLE_include_directive : require
#include "rt_payload.glsl"
#include "rt_uniforms.glsl"

layout(location = 0) rayPayloadInEXT RayPayload payload;

void main() {
    const vec3 n =
        flatWorldNormal(uint(gl_InstanceCustomIndexEXT), uint(gl_PrimitiveID), gl_WorldToObjectEXT);
    payload.color = vec4(n * 0.5 + 0.5, 1.0);
}
