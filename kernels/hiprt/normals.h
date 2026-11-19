// HIPRT trace kernel of rtx-viewer: flat world-space normals of the closest hit, the same image
// as shaders/rt_normals (Vulkan RT pipeline) and shaders/rq_normals (Vulkan ray query).
// Compiled at run time by HIPRT (hiprtc); the C++ mirror of the structs is in
// src/render/hiprt/hiprt_renderer.cpp. Device code: not clang-tidy checked.

#include <hiprt/hiprt_device.h>

struct ObjectGeometry {
    const float* positions;       // three floats per vertex (12-byte stride), as loaded
    const unsigned int* indices;  // triangle list
};

struct FrameParams {
    float viewInverse[16];  // column-major (glm::mat4)
    float projInverse[16];
    hiprtScene scene;
    float4* output;                 // width * height texels, row-major, top row first
    const ObjectGeometry* objects;  // indexed by instance id (object order)
    unsigned int width;
    unsigned int height;
    float4 background;
    hiprtGlobalStackBuffer stack;  // dynamic global stack: deep BVHs overflow the private one
};

#define RTX_BLOCK_SIZE 64         // 8 x 8 threads, must match the launch
#define RTX_SHARED_STACK_SIZE 16  // stack entries per thread kept in shared memory

__device__ inline float4 mulColumnMajor(const float* m, const float4 v) {
    return make_float4(m[0] * v.x + m[4] * v.y + m[8] * v.z + m[12] * v.w,
                       m[1] * v.x + m[5] * v.y + m[9] * v.z + m[13] * v.w,
                       m[2] * v.x + m[6] * v.y + m[10] * v.z + m[14] * v.w,
                       m[3] * v.x + m[7] * v.y + m[11] * v.z + m[15] * v.w);
}

__device__ inline float3 normalize3(const float3 v) {
    const float len = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
    return make_float3(v.x / len, v.y / len, v.z / len);
}

// Primary ray through the centre of `pixel`, identical to primaryRay() in
// shaders/common/rt_uniforms.glsl (the projection carries the Vulkan Y flip).
__device__ inline hiprtRay primaryRay(const FrameParams& p, const unsigned int x,
                                      const unsigned int y) {
    const float ndcX = ((static_cast<float>(x) + 0.5f) / static_cast<float>(p.width)) * 2.0f - 1.0f;
    const float ndcY =
        ((static_cast<float>(y) + 0.5f) / static_cast<float>(p.height)) * 2.0f - 1.0f;
    const float4 o = mulColumnMajor(p.viewInverse, make_float4(0.0f, 0.0f, 0.0f, 1.0f));
    const float4 target = mulColumnMajor(p.projInverse, make_float4(ndcX, ndcY, 1.0f, 1.0f));
    const float3 dirView =
        normalize3(make_float3(target.x / target.w, target.y / target.w, target.z / target.w));
    const float4 d =
        mulColumnMajor(p.viewInverse, make_float4(dirView.x, dirView.y, dirView.z, 0.0f));
    hiprtRay ray;
    ray.origin = make_float3(o.x, o.y, o.z);
    ray.direction = make_float3(d.x, d.y, d.z);
    ray.minT = 0.0f;
    ray.maxT = 1.0e6f;
    return ray;
}

__device__ inline float3 vertexPosition(const float* positions, const unsigned int index) {
    return make_float3(positions[3 * index], positions[3 * index + 1], positions[3 * index + 2]);
}

// Flat world-space normal of triangle `primitive` of instance `instanceId`: cross product in
// object space, transformed with the inverse-transpose of the instance transform (row-major
// world-to-object matrix W: n_world = W^T * n_object). Never flipped toward the ray.
__device__ inline float3 flatWorldNormal(const FrameParams& p, const unsigned int instanceId,
                                         const unsigned int primitive) {
    const ObjectGeometry geometry = p.objects[instanceId];
    const unsigned int base = 3 * primitive;
    const float3 p0 = vertexPosition(geometry.positions, geometry.indices[base + 0]);
    const float3 p1 = vertexPosition(geometry.positions, geometry.indices[base + 1]);
    const float3 p2 = vertexPosition(geometry.positions, geometry.indices[base + 2]);
    const float3 e1 = make_float3(p1.x - p0.x, p1.y - p0.y, p1.z - p0.z);
    const float3 e2 = make_float3(p2.x - p0.x, p2.y - p0.y, p2.z - p0.z);
    const float3 n = make_float3(e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z,
                                 e1.x * e2.y - e1.y * e2.x);
    const hiprtFrameMatrix w = hiprtGetWorldToObjectFrameMatrix(p.scene, instanceId);
    const float3 t =
        make_float3(w.matrix[0][0] * n.x + w.matrix[1][0] * n.y + w.matrix[2][0] * n.z,
                    w.matrix[0][1] * n.x + w.matrix[1][1] * n.y + w.matrix[2][1] * n.z,
                    w.matrix[0][2] * n.x + w.matrix[1][2] * n.y + w.matrix[2][2] * n.z);
    return normalize3(t);
}

HIPRT_KERNEL void normalsKernel(const FrameParams* params) {
    const FrameParams& p = *params;
    const unsigned int x = blockIdx.x * blockDim.x + threadIdx.x;
    const unsigned int y = blockIdx.y * blockDim.y + threadIdx.y;
    if (x >= p.width || y >= p.height) {
        return;
    }

    // Dynamic global stack (shared-memory cache + per-wave global slots): the 64-entry private
    // stack overflows on deep BVHs of ~1M-triangle meshes.
    __shared__ unsigned int sharedStackCache[RTX_SHARED_STACK_SIZE * RTX_BLOCK_SIZE];
    hiprtSharedStackBuffer sharedStack{RTX_SHARED_STACK_SIZE, sharedStackCache};
    hiprtDynamicStack stack(p.stack, sharedStack);
    hiprtPrivateInstanceStack instanceStack;

    float4 color = p.background;
    if (p.scene != nullptr) {  // an empty scene has no hiprtScene; everything misses
        const hiprtRay ray = primaryRay(p, x, y);
        hiprtSceneTraversalClosestCustomStack<hiprtDynamicStack, hiprtPrivateInstanceStack>
            traversal(p.scene, ray, stack, instanceStack, hiprtFullRayMask);
        const hiprtHit hit = traversal.getNextHit();
        if (hit.hasHit()) {
            const float3 n = flatWorldNormal(p, hit.instanceID, hit.primID);
            color = make_float4(n.x * 0.5f + 0.5f, n.y * 0.5f + 0.5f, n.z * 0.5f + 0.5f, 1.0f);
        }
    }
    p.output[y * p.width + x] = color;
}
