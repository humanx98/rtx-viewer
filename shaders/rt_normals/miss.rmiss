#version 460
#extension GL_GOOGLE_include_directive : require
#include "rt_payload.glsl"
#include "rt_uniforms.glsl"

layout(location = 0) rayPayloadInEXT RayPayload payload;

void main() {
    payload.color = u.backgroundColor;
}
