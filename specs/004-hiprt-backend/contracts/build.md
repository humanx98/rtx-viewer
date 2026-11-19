# Contract: Build, options and run-time paths

## CMake

| Item | Value |
|------|-------|
| Option | `RTX_ENABLE_HIPRT` (BOOL, default ON) |
| Detection | `cmake/FindHipRuntime.cmake`: first of `HIP_PATH` (cache var), `$ENV{HIP_PATH}`, `$ENV{ROCM_PATH}`, `/opt/rocm` containing `lib/libamdhip64.so` and `lib/libhiprtc.so` |
| Results | `RTX_HAVE_HIPRT` (ON/OFF), `RTX_HIP_ROOT`, `RTX_HIP_LIB_DIR` |
| Status lines | `HIPRT backend: enabled (HIP runtime at <root>)` / `HIPRT backend: disabled (<reason>; pass -DHIP_PATH=<rocm root> to enable)` |
| Submodule | `third_party/HIPRT` → https://github.com/GPUOpen-LibrariesAndSDKs/HIPRT at `0629d08` (3.2.0); listed in `cmake/ThirdParty.cmake` as optional (missing only fails when `RTX_HAVE_HIPRT`) |
| Target `rtx_hiprt_lib` (third_party) | STATIC; sources per research R1; `cxx_std_17`; `-w`; defines `HIPRT_ROOT_DIRECTORY="<source>/third_party/HIPRT"`, `__HIP_PLATFORM_AMD__`; includes `${CMAKE_BINARY_DIR}/generated/hiprt`, `third_party/HIPRT`, `third_party/HIPRT/contrib/Orochi` (SYSTEM); links `dl`, `Threads::Threads` |
| Generated headers | `generated/hiprt/hiprt/hiprt.h`, `hiprtew.h` from the `.in` files with `@HIPRT_VERSION_STR@` → `"03002"` (from `version.txt`: major*1000+minor, zero-padded to 5) |
| Target `rtx_hiprt` (src) | STATIC; `render/hiprt/hiprt_renderer.cpp`, `render/hiprt/hip_runtime.cpp`; PUBLIC `rtx_render_api rtx_hiprt_support`, PRIVATE `rtx_hiprt_lib`; define `RTX_HIP_LIB_DIR="<lib dir>"`; embeds `kernels/hiprt/normals.h` as `rtx::render::hiprt::kNormalsKernelSource` via `rtx_embed_text` |
| Target `rtx_hiprt_support` (src, always built) | STATIC, pure CPU: `render/hiprt/support.cpp` (`describeHipDevice`, `frameMatrix`); linked by the unit tests |
| `rtx_render_api` | PUBLIC define `RTX_HAVE_HIPRT=1` when enabled |
| `rtx-viewer` | links `rtx_hiprt` when enabled; `BUILD_RPATH` += `RTX_HIP_LIB_DIR` |
| Quality gates | `src/render/hiprt/*.cpp` are tidy-checked like every project file; `kernels/hiprt/normals.h` is formatted (`format` globs gain `kernels/*.h`) but not tidy-checked (device code) |
| Isolation check | `src/render/hiprt/hiprt_renderer.hpp` and `support.hpp` join the shared-header list; forbidden patterns gain `hip[A-Z]`, `hiprt[A-Z]`, `oro[A-Z]` |

## Run time (build tree only)

- HIP runtime: loaded from `RTX_HIP_LIB_DIR` (explicit candidates) with the executable's
  `RUNPATH` as fallback; no environment variable required.
- HIPRT sources: `HIPRT_ROOT_DIRECTORY` (absolute, baked).
- Kernel cache: `<dir of executable>/hiprt_cache/` (`build/<preset>/src/hiprt_cache`), created
  by the backend if missing; removal = clean cache.
- Relocating the binary is unsupported (spec clarification).
