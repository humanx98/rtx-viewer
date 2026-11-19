# Data Model: HIPRT Backend

Pure types live in `rtx_render_api` / `rtx_hiprt_support` (no HIP types); everything that holds a
HIP or HIPRT handle lives in `src/render/hiprt/*.cpp`.

## Backend registry (extended, `render/backend_registry.hpp`)

| Entity | Fields | Rules |
|--------|--------|-------|
| `BackendId` | `VulkanRtPipeline`, `VulkanRayQuery`, `Hiprt` (last only `#ifdef RTX_HAVE_HIPRT`) | list order fixed |
| `BackendDescriptor` (HIPRT) | `name = "HIPRT"`, `cliId = "hiprt"`, `requirements = {minApiVersion 0, required = Hip, requireDiscrete = true}`, `preparationText = "Compiling HIPRT kernels…"` (empty for Vulkan backends) | `preparationText` is what the switching overlay shows when the backend's kernel cache is cold |
| `BackendDeviceList` | `BackendId id; std::vector<DeviceInfo> devices; std::string unavailableReason` | `unavailableReason` non-empty ⇔ the list could not be obtained (`HIP runtime not found`, `No HIP devices`); then `devices` is empty |
| `BackendAvailability` | unchanged (`backend`, `supported`, `reason`) | supported ⇔ some device in its list is selectable; reason = `unavailableReason`, else joined `<device>: <reason>`, else `No devices` |

## Device description (extended, `render/device_info.hpp`)

- `DeviceCapabilities::Hip = 1U << 9` — set on every device reported through HIP; its reason
  text in `device_selection.cpp` is `HIP device` (so a non-HIP device evaluated against HIPRT
  reads `Missing HIP device`).
- `HipDeviceDescription` (`render/hiprt/support.hpp`, plain data): `std::string name; bool
  integrated; std::uint32_t pciDomain, pciBus, pciDevice; std::uint32_t runtimeVersion` (raw HIP
  value, e.g. 71600000 for 7.16).
- `describeHipDevice(std::uint32_t ordinal, const HipDeviceDescription&) → DeviceInfo`:
  `vendorId = 0x1002`, `type = Integrated | Discrete`, `apiVersion = makeApiVersion(v / 10'000'000,
  (v / 100'000) % 100)`, `capabilities = Hip`, `identity.pci = {domain, bus, device, 0}`, `uuid`
  zero.
- `frameMatrix(const glm::mat4& placement) → std::array<float, 12>`: row-major 3×4,
  `m[r*4 + c] = placement[c][r]` (glm is column-major).

## Kernel-side data (`kernels/hiprt/normals.h`, mirrored in `render/hiprt/hiprt_renderer.cpp`)

```text
struct FrameParams {            // one device copy, uploaded before the timed launch
    float viewInverse[16];      // column-major, as glm::mat4
    float projInverse[16];
    hiprtScene scene;
    float4* output;             // width * height texels, row-major, top row first
    const ObjectGeometry* objects;  // indexed by instance id
    uint32_t width, height;
    float4 background;          // (0.1, 0.1, 0.1, 1)
};
struct ObjectGeometry { const float* positions; const uint32_t* indices; };
```

Pixel meaning is the one of feature 001: hit → `normalize(worldNormal) * 0.5 + 0.5`, alpha 1;
miss → background. Instance id = index of the object in `SceneObjects` (addObject order).

## HIPRT renderer state (`render/hiprt/hiprt_renderer.cpp`, not shared)

| Object | Owns | Lifetime |
|--------|------|----------|
| `HipRuntime` (singleton, lazy) | `oroInitialize` result, device descriptions | process |
| `HiprtRenderer : Renderer` | `oroCtx`, `oroStream`, `hiprtContext` (cache dir set), compiled `hiprtApiFunction`, two `oroEvent`s, output buffer + host vector, `FrameParams` device copy, objects (see below), `hiprtScene` | create → destroy on switch |
| `HiprtObject` | positions buffer, indices buffer, `hiprtGeometry`, placement | until the renderer is destroyed |
| Kernel cache | `<exe dir>/hiprt_cache/` files written by HIPRT | build directory |

State transitions of the application are unchanged (Idle / Loading / Switching /
RebuildingViewport / NoDevice); creation of the HIPRT renderer happens inside `performSwitch`
or at startup, blocking, with the overlay text chosen by `preparationText` + `kernelCacheWarm`.
