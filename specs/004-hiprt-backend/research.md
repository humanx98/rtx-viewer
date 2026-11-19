# Research: HIPRT Backend

Facts below come from the HIPRT 3.2.0 checkout used for the spike (tag `3.2.0.ceba893`, commit
`0629d08`), its CMake build on the dev machine (`-DBITCODE=OFF -DFORCE_DISABLE_CUDA=ON
-DHIP_PATH=<TheRock install>`), its unit tests (pass on the RX 6800M, gfx1031) and the HIP
headers of the local ROCm (7.16, TheRock tarball at
`/home/humanx98/my_space/code/therock-tarball/install`).

## R1. How HIPRT is built into the project

**Decision**: add HIPRT as the submodule `third_party/HIPRT` (pinned at `0629d08`) and build it
from our own CMake target in `third_party/CMakeLists.txt` — a STATIC library `rtx_hiprt_lib`
made of `hiprt/*.cpp` (without `hiprt/bitcodes/`), `contrib/Orochi/Orochi/*.cpp`,
`contrib/Orochi/contrib/hipew/src/*.cpp` and `contrib/Orochi/ParallelPrimitives/*.cpp`, compiled
as C++17 with `-w`, linked with `dl` and `Threads`. `hiprt/hiprt.h` and `hiprt/hiprtew.h` are
generated from the `.in` files (the `@HIPRT_VERSION_STR@` placeholder, `03002` from
`version.txt`) into `${CMAKE_BINARY_DIR}/generated/hiprt/hiprt/`, which is put on the include
path before the submodule root so `#include <hiprt/hiprt.h>` resolves to the generated copy.

**Rationale**: HIPRT's own `CMakeLists.txt` force-sets `CMAKE_CONFIGURATION_TYPES`, builds a
SHARED library, a unit-test executable and install rules, and needs Python for the bake paths;
`add_subdirectory` would drag that into our build. Its library is nothing more than the glob
above (it does not need HIP headers from ROCm at build time: Orochi carries its own HIP API
declarations). A static library also puts HIPRT, Orochi and hipew in the same link unit as
the backend, which matters for R3 (one hipew instance) and avoids an rpath to a build-tree
`.so`. HIPRT does not export the Orochi symbols (`nm -D` of `libhiprt0300264.so` shows no
`oro*`), so the application has to compile Orochi itself anyway — exactly what HIPRT's own unit
test does.

**Alternatives**: `add_subdirectory(third_party/HIPRT)` with `NO_UNITTEST=ON` (rejected: global
cache pollution, shared library placement); a prebuilt HIPRT (rejected by the constitution:
submodules only, no binaries).

## R2. HIPRT needs its source tree at run time

HIPRT compiles its own BVH builder kernels (`hiprt/impl/BvhBuilderKernels.h`, radix sort) and
the application's trace kernel with hiprtc at run time, adding `-I<root>` where `root` is
`Utility::getRootDir()`: the compile-time macro `HIPRT_ROOT_DIRECTORY` if defined, else the
`HIPRT_PATH` environment variable, else `..` (relative to the current directory — which is why
the unit test must run from `dist/bin/Release`).

**Decision**: define `HIPRT_ROOT_DIRECTORY="${CMAKE_SOURCE_DIR}/third_party/HIPRT"` on
`rtx_hiprt_lib`. No environment variable, no dependency on the current directory (FR-013a,
SC-006); the binary is tied to the build machine, as the clarified spec allows.

## R3. Finding the HIP runtime at run time

Orochi loads `libamdhip64.so` and `libhiprtc.so` with `dlopen` through hipew. The default
candidate lists (`hiprt/hiprt_libpath.h`) try the bare name first, then `/opt/rocm/lib/...`
and versioned names; `hiprtGetHipPaths()` also prepends candidates derived from the `HIP_PATH`
/ `ROCM_PATH` environment variables. On the dev machine ROCm is not under `/opt/rocm` and no
variable is set, which is why the spike needed `LD_LIBRARY_PATH`.

`hiprtCreateContext` calls `oroInitialize(ORO_API_HIP, 0, hiprtGetHipPaths(),
hiprtGetHiprtcPaths())` itself (`hiprt/impl/hiprt.cpp:36`); the application calls
`oroInitialize` too, for device enumeration before any context exists. Both calls hit the same
hipew globals (same static link unit).

**Decision**: two complementary measures, both fixed at configure time:

1. The backend calls `oroInitialize` first, with explicit candidate lists
   `{"<RTX_HIP_LIB_DIR>/libamdhip64.so", "libamdhip64.so", nullptr}` and the same for
   `libhiprtc.so`, where `RTX_HIP_LIB_DIR` is a compile definition from the detected HIP
   installation. hipew's loader is initialised once; HIPRT's later call finds it initialised.
2. `BUILD_RPATH` of the `rtx-viewer` executable gains `<RTX_HIP_LIB_DIR>` so that even a bare
   `dlopen("libamdhip64.so")` issued from code in the executable resolves through its
   `DT_RUNPATH`.

If `oroInitialize` fails, the backend reports `HIP runtime not found` and is listed as
unsupported (FR-012). Verification of (1) against HIPRT's second `oroInitialize` is the first
implementation task; (2) is the safety net.

## R4. HIP detection at configure time

**Decision**: `cmake/FindHipRuntime.cmake`: `RTX_ENABLE_HIPRT` option (default ON); the HIP root
is the first of `HIP_PATH` (CMake variable), `$ENV{HIP_PATH}`, `$ENV{ROCM_PATH}`, `/opt/rocm`
that contains `lib/libamdhip64.so` and `lib/libhiprtc.so`. Found → `RTX_HAVE_HIPRT=ON`,
`RTX_HIP_LIB_DIR=<root>/lib`, status line `HIPRT backend: enabled (HIP runtime at <root>)`.
Not found (or option off) → `RTX_HAVE_HIPRT=OFF`, status line `HIPRT backend: disabled
(<reason>; set HIP_PATH to enable)`; configuration continues and the submodule is not built
(FR-011, FR-013). Nothing else from ROCm is needed: HIPRT compiles kernels through hiprtc at run
time and Orochi has its own HIP declarations, so no `hipcc`, no HIP headers at build time.

On the dev machine the value is `HIP_PATH=/home/humanx98/my_space/code/therock-tarball/install`,
passed once on the configure command line (cached); `CMakeUserPresets.json` is the place for a
personal default (gitignored).

## R5. Device enumeration and identity

`oroGetDeviceCount` / `oroGetDeviceProperties` (HIP `hipDeviceProp_t`, R0600 layout) give
`name`, `integrated` (APU vs dGPU), `pciDomainID`, `pciBusID`, `pciDeviceID` and
`gcnArchName`. The Vulkan side has the same PCI triple from `VK_EXT_pci_bus_info` (feature
003); the function number is 0 on both sides.

**Decision**: the backend's device list is the HIP device list in HIP order; each device becomes
a `DeviceInfo` through a pure function (`describeHipDevice`, unit tested): `id` = HIP ordinal,
`vendorId` = 0x1002, `type` = `Integrated` when `integrated != 0` else `Discrete`,
`apiVersion` = packed HIP runtime version (`hipRuntimeGetVersion`: major = v / 10 000 000,
minor = (v / 100 000) % 100), `capabilities` = `DeviceCapabilities::Hip` (new bit), `identity.pci`
= {domain, bus, device, 0}. HIPRT's requirements are `required = Hip`, `requireDiscrete = true`,
so integrated AMD GPUs are listed disabled with the existing `Integrated GPU` reason (device
policy, edge case) and `defaultDeviceFor(candidates, currentVulkanDevice)` picks the HIP device
with the same PCI address, else the first selectable one (FR-006). On the dev machine the RX
6800M is `0000:03:00.0` on both APIs.

## R6. Backend availability with per-backend device lists

Feature 002's `evaluateBackends(const DeviceInfo&)` and `chooseStartupBackend(devices,
preferred)` evaluate every backend against the single Vulkan device list. HIPRT has its own
list (and may have none: HIP missing).

**Decision**: generalise the pure registry: `struct BackendDeviceList { BackendId id;
std::vector<DeviceInfo> devices; std::string unavailableReason; }` (reason non-empty when the
list could not be obtained, e.g. `HIP runtime not found`). `evaluateBackends(span<const
BackendDeviceList>)` returns one `BackendAvailability` per known backend: supported when its
list has a selectable device, else the reason (`unavailableReason`, or the joined per-device
reasons, or `No devices`). `chooseStartupBackend(span<const BackendDeviceList>, preferred)` uses
the same rule in list order. The old single-device overloads are removed (callers updated:
`application.cpp`, tests). The application builds the lists once at startup (Vulkan lists from
the instance, the HIPRT list from `hiprt::enumerateHipDevices()`), keeps them, and reuses them
for the backend radios, the startup choice and the device list of the selected backend.

## R7. The HIPRT backend is a compile-time member of the registry

**Decision**: `BackendId::Hiprt` and its descriptor (`HIPRT`, cli id `hiprt`, third in the list)
exist only when `RTX_HAVE_HIPRT` is defined (a PUBLIC compile definition of `rtx_render_api`,
set from the CMake result). With HIPRT disabled, `knownBackends()` has two entries and
`parseBackendId("hiprt")` is `nullopt` → the existing "Unknown backend" message (FR-011, US4-1).
Unit tests read the same definition (`REQUIRE(knownBackends().size() == kBackendCount)`), so
they pass in both configurations without ROCm.

## R8. Kernel source, compilation and cache

- The trace kernel is one HIP source file, `kernels/hiprt/normals.h`, embedded into the backend
  as a C string at build time (`rtx_embed_text`, next to `EmbedSpirv`), compiled with
  `hiprtBuildTraceKernels(ctx, 1, {"normalsKernel"}, src, "rtx_normals", 0, nullptr, nullptr,
  numOptions, options, 1, 1, nullptr, &function, nullptr, /*cache*/ true)`. HIPRT adds
  `-I<root>` (so `#include <hiprt/hiprt_device.h>` works), `-std=c++17`,
  `--offload-arch=<gcnArchName>` and `-D__USE_HIP__`; it adds `-ffast-math` only to its own
  kernels, not to the trace kernel, and the backend passes no fast-math option either (image
  parity with the Vulkan shaders, which use default precision).
- Cache: `hiprtSetCacheDirPath(ctx, "<dir of /proc/self/exe>/hiprt_cache")` right after
  `hiprtCreateContext`; HIPRT names cache files from a hash of module name + source + options
  and the device name and verifies a checksum file, so a rebuilt viewer, changed options or
  another GPU never reuse a stale entry (edge case). Unwritable directory: HIPRT logs and keeps
  the in-memory binary; the backend logs a warning when it cannot create the directory
  (FR-010). `build/<preset>/src/hiprt_cache` is inside `build/`, already gitignored.
- Spike timings on the RX 6800M: first trace-kernel compile ≈ 37 s, cached ≈ 1.5 s (within
  SC-002); HIPRT's own BVH kernels are cached the same way.
- "Compiling HIPRT kernels…" (FR-008): the backend exposes `kernelCacheWarm(cacheDir)` =
  the directory contains at least one cache file. The application's switching overlay shows
  `Compiling HIPRT kernels…` instead of `Switching to HIPRT on <gpu>…` when the target backend
  is HIPRT and the cache is cold; the overlay is presented one frame before the blocking
  creation, as in feature 002. (Best effort: a warm directory for another GPU shows the
  switching text and still stalls — acceptable, documented in the spec's assumptions.)

## R9. Scene, instances and the normal convention

- Per object: device buffers for positions (float3, 12-byte stride, as loaded) and triangle
  indices (uint32), a `hiprtGeometry` built from `hiprtTriangleMeshPrimitive` with
  `hiprtBuildFlagBitPreferHighQualityBuild` (FR-004a; temporary buffer from
  `hiprtGetGeometryBuildTemporaryBufferSize`). The scene is rebuilt on every `addObject` from
  all instances (`hiprtInstance{type = hiprtInstanceTypeGeometry}`, `hiprtFrameMatrix` rows =
  rows of the placement matrix, `frameType = hiprtFrameTypeMatrix`), like the Vulkan TLAS.
- An object table on the device (`{vertexPtr, indexPtr}` per instance, instance index =
  object order) lets the kernel recompute the flat normal exactly like `flatWorldNormal` in
  `shaders/common/rt_uniforms.glsl`: `n_obj = cross(p1 - p0, p2 - p0)`, `n_world = normalize(Wᵀ
  · n_obj)` with `W` the 3×3 part of `hiprtGetWorldToObjectFrameMatrix(scene, instanceID)`
  (`float3 r = {W.row0·n, W.row1·n, W.row2·n}` is the object→world transform of a vector;
  the inverse-transpose is the transposed product, i.e. column dot products). `hit.normal` of
  HIPRT is not used (its orientation and magnitude are HIPRT-defined).
- Rays: `primaryRay` ported verbatim (same `CameraData` matrices, pixel centre + 0.5, same
  normalisation), `hiprtRay{origin, 0, direction, 1e6}`, `hiprtSceneTraversalClosest` with the
  default private stack and `hiprtFullRayMask`; HIPRT tests both faces (no culling), like
  `gl_RayFlagsOpaqueEXT` without cull flags. Miss → background `(0.1, 0.1, 0.1, 1)`.
- Output: `float4` buffer, row-major, top row first, written as `out[y * width + x]`.

## R10. Timing and the frame path

- Events on the backend's stream: `oroEventRecord(start)`, `oroModuleLaunchKernel(…)`,
  `oroEventRecord(stop)`, `oroEventSynchronize(stop)`, `oroEventElapsedTime(&ms, start, stop)`.
  Uniform upload (`oroMemcpyHtoD` of the camera block) happens before `start`; the readback
  (`oroMemcpyDtoH` into the host `std::vector<glm::vec4>`) after `stop`. Same scope as the
  Vulkan timestamps (dispatch only), same units (ms), same `GPU trace time (avg 0.5 s)` label
  through the unchanged `RollingStats` (Principle IV).
- The host vector is the CPU-visible copy of the frame contract; `FrameView` spans it; the
  viewport upload is unchanged (Principle III).
- Extent change: free and reallocate the device output buffer and resize the host vector.

## Implementation findings (2026-11-19)

- **R3 verified**: `oroInitialize` with the configure-time library paths loads the HIP runtime
  without any environment variable; HIPRT's own `oroInitialize` inside `hiprtCreateContext` is a
  no-op afterwards (hipew initialises once). `BUILD_RPATH` stays as the fallback.
- **HIPRT expects the raw HIP ordinal**: `hiprtContextCreationInput::device` must be
  `oroGetRawDevice(device)`, not the packed `oroDevice` that `oroDeviceGet` returns (HIPRT packs
  it itself); the packed value yields `invalid device ordinal`.
- **Custom function table**: `hiprtBuildTraceKernels` with `numGeomTypes = numRayTypes = 0` and
  `funcNameSets = nullptr`; non-zero counts with a null table index an empty vector.
- **Module ownership**: the module returned by `hiprtBuildTraceKernels` is in HIPRT's module
  cache and is unloaded by `hiprtDestroyContext`; unloading it again fails at context
  destruction (`named symbol not found`).
- **Empty scene**: an empty `hiprtScene` does not exist (nullptr); the kernel skips traversal and
  writes the background, like the Vulkan backends with an empty TLAS. (A null scene handed to
  the traversal faults at address 0.)
- **Traversal stack**: the kernel uses HIPRT's dynamic global stack (`hiprtDynamicStack`, 64
  entries, 16 of them in shared memory per thread, 8×8 blocks) created once per renderer with
  `hiprtStackTypeDynamic`; the private 64-entry stack would be the simpler choice but HIPRT's
  own tests use the global/dynamic stack for large scenes. `hiprtGlobalStack` (static
  assignment) must not be paired with a dynamic buffer.
- **Primary context**: renderers share the device's primary HIP context
  (`hipDevicePrimaryCtxRetain`, kept by `HipRuntime`) instead of creating a context each
  (`hipCtxCreate` is deprecated). Resident memory still grows by about 1 MB per HIPRT renderer
  creation (HIPRT-internal: compiler test program / module cache), 320 → 374 MB over 30
  create/destroy cycles on the cube; within SC-003 for 10 switches.
- **Caches**: besides `hiprt_cache`, the HIP compiler keeps its own code cache (comgr), so
  deleting `hiprt_cache` alone gives a ~2 s "cold" start; `AMD_COMGR_CACHE=0` reproduces the
  true first-run cost (36 s on the dev machine, of which 0.9 s is the trace kernel and the rest
  HIPRT's BVH kernels compiled at context creation).
- **Unwritable cache directory**: HIPRT fails the kernel build when it cannot write the cache
  file (it does not fall back to in-memory), so the backend probes the directory and switches to
  `<tmp>/rtx-viewer-hiprt-cache` with a warning (FR-010).
- **Startup overlay**: the startup renderer is built through the switch path on the second frame
  (`pendingSwitch_` set in `initialize()`), so one frame with the overlay is presented before a
  blocking creation; a startup failure falls back to the next supported backend in list order.
- **Image parity**: cube, two-object scene and the 1M sphere are bit-identical (max channel
  diff 0–1); `lucy.obj` (449k triangles) differs in 10 of 1.03M pixels by up to 27/255 — pixels
  on shared triangle edges where the two intersectors pick the neighbouring triangle (CPU
  double-precision casts show HIPRT matches the exact closest hit in 6 of 8 cases; build flags
  do not change the set). This exceeds the spec's "no pixel beyond 8/255" (FR-002 / SC-001)
  while meeting the 99.9 % within 2/255 part; kept strict and recorded as a known deviation in
  validation.md.
