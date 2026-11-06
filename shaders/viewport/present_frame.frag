#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

// The Viewport's own uniform buffer (separate from any renderer's).
layout(set = 0, binding = 0, std140) uniform ViewportUniforms {
    uint64_t frameAddress;
    uvec2 frameExtent;
    ivec2 panelOrigin;  // top-left of the frame in framebuffer pixels
    uint srgbCompensate;
}
u;

layout(buffer_reference, std430) buffer FrameTexels {
    vec4 texels[];
};

layout(location = 0) out vec4 outColor;

float srgbToLinear(float c) {
    return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

void main() {
    const ivec2 p = ivec2(gl_FragCoord.xy) - u.panelOrigin;
    if (p.x < 0 || p.y < 0 || p.x >= int(u.frameExtent.x) || p.y >= int(u.frameExtent.y)) {
        discard;
    }
    // 1:1 texel fetch by buffer address: no sampler, no filtering.
    vec4 c = FrameTexels(u.frameAddress).texels[uint(p.y) * u.frameExtent.x + uint(p.x)];
    if (u.srgbCompensate != 0u) {
        // The swapchain encodes to sRGB on write; pre-decode so the stored value is shown as is.
        c.rgb = vec3(srgbToLinear(c.r), srgbToLinear(c.g), srgbToLinear(c.b));
    }
    outColor = vec4(c.rgb, 1.0);
}
