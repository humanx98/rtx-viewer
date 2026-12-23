# Contract: Build

| Item | Linux | Windows |
|------|-------|---------|
| Compiler | GCC 14+, Clang 18+ | MSVC 19.50+, x64; anything else fails configuration with a hint to use an x64 developer prompt |
| Presets | `debug`, `release` | the same |
| Vulkan | SDK or system packages | LunarG SDK (`VULKAN_SDK`) |
| System packages | GTK3, X11, Wayland, xkbcommon through pkg-config | none |
| HIP | `<root>/lib/libamdhip64.so`, `libhiprtc.so` | `<root>/bin/amdhip64_*.dll`, `hiprtc*.dll` |
| HIP roots | `HIP_PATH` (cache, environment), `ROCM_PATH`, `/opt/rocm` | `HIP_PATH` (cache, environment), `ROCM_PATH` |

- The configure output keeps the lines `HIPRT backend: enabled (HIP runtime <version> at <root>)` and
  `HIPRT backend: disabled (<reason>)`.
- `FindHipRuntime.cmake` sets `RTX_HIP_LIBRARY` and `RTX_HIPRTC_LIBRARY` (full paths) on both
  platforms; `RTX_HIP_LIB_DIR` stays for the Linux run path.
- Targets `format-check`, `format`, `tidy`, `quality` exist on both platforms.
- The viewer starts from the build tree without a developer prompt and without copied files.
