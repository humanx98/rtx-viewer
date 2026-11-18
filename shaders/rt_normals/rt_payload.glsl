// Ray payload shared by the RT pipeline stages (raygen, closest hit, miss).
#extension GL_EXT_ray_tracing : require

struct RayPayload {
    vec4 color;
};
