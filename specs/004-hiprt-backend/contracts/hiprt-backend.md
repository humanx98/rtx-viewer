# Contract: HIPRT backend public header

`src/render/hiprt/hiprt_renderer.hpp` (library `rtx_hiprt`, built only when `RTX_HAVE_HIPRT`).
No HIP / HIPRT / Orochi types (constitution II); they stay in the `.cpp` files of the directory.

```cpp
namespace rtx::render::hiprt {

// Requirements from the registry (required = DeviceCapabilities::Hip, requireDiscrete = true).
[[nodiscard]] BackendRequirements requirements();

// Every device HIP reports, in HIP ordinal order (DeviceInfo::id = ordinal), through
// describeHipDevice(). Error{NoCapableDevice, "HIP runtime not found"} when the runtime
// libraries cannot be loaded; Error{NoCapableDevice, "No HIP devices"} for an empty list.
// Loads the runtime once per process (paths fixed at build time, see research R3).
[[nodiscard]] std::expected<std::vector<DeviceInfo>, core::Error> enumerateHipDevices();

// Directory HIPRT caches compiled kernels in: <directory of the executable>/hiprt_cache.
[[nodiscard]] std::filesystem::path kernelCacheDirectory();

// True when kernelCacheDirectory() exists and holds at least one file (best effort; drives
// the "Compiling HIPRT kernels…" overlay text).
[[nodiscard]] bool kernelCacheWarm();

// Creates the renderer on HIP device `deviceId` (must be selectable for requirements()).
// Blocks while the trace kernel compiles (tens of seconds on a cold cache). Errors:
// NoCapableDevice (bad id / not selectable), Vulkan-equivalent code for HIP/HIPRT failures
// (ErrorCode::Hip, new) with the HIPRT or HIP error text, e.g. "hiprtBuildTraceKernels failed:
// ...".
[[nodiscard]] std::expected<std::unique_ptr<Renderer>, core::Error>
createHiprtRenderer(std::uint32_t deviceId);

}  // namespace rtx::render::hiprt
```

## Renderer behaviour (same contract as the Vulkan backends)

- `name()` = `"HIPRT"`; `device()` = the `DeviceInfo` of the HIP device.
- `addObject(id, mesh, placement)`: uploads positions/indices, builds the geometry (high
  quality), rebuilds the scene with every object so far, uploads the object table; waits for
  completion. Errors are returned, never thrown; a failed add leaves the previous scene valid.
- `render(camera, extent)`: ensures the output buffers match `extent`, uploads `FrameParams`,
  records start event, launches `normalsKernel` (block 8×8, grid ⌈w/8⌉×⌈h/8⌉), records stop,
  synchronises, reads back into the host vector; returns `FrameView` over the host vector and
  `gpuTimeMs` from `oroEventElapsedTime`. The view stays valid until the next `render`,
  `addObject` or destruction.
- Destruction: synchronises the stream, destroys scene, geometries, buffers, events, function
  module, HIPRT context, stream and HIP context — in that order.

## `core::ErrorCode`

Gains `Hip` (HIP / HIPRT runtime failure). Message format: `<api call> failed: <error name>`.
