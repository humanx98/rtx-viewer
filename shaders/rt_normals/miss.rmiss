#version 460
#extension GL_GOOGLE_include_directive : require
#include "rt_common.glsl"

layout(location = 0) rayPayloadInEXT RayPayload payload;

void main() {
    payload.color = u.backgroundColor;
}
