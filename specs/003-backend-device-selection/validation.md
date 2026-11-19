# Validation Record: Backend and Device Selection for Renderer and Viewport

**Date**: 2026-11-19 | **Machine**: Linux (Wayland), AMD Radeon RX 6800M (RADV NAVI22) +
AMD Radeon Graphics (RADV RENOIR, integrated) + llvmpipe, Vulkan SDK 1.4.363.1, GCC 15.2 |
**Builds**: `debug` (validation layer on) for correctness, `release` for warnings

Scenario numbers refer to [quickstart.md](quickstart.md). "Auto" runs were driven with
`--gpu`, `--viewport-gpu`, `RTX_VIEWER_DUMP_FRAME`, `RTX_VIEWER_SWITCH_TEST` and
`RTX_VIEWER_VIEWPORT_SWITCH_TEST`; "Manual" scenarios need a person at the window.

## Automated gates

| Gate | Result |
|------|--------|
| `cmake --preset debug` / `release` build, `-Werror` | PASS, zero warnings |
| `ctest --preset debug` (62 Catch2 tests incl. new device-selection tests: `sameDevice`, presentation policy, `matchDevice`, `defaultDeviceFor`; `compare_frames_selftest`, `header_isolation`) | PASS 64/64 |
| `tests/isolation_check.cmake` (23 shared headers; `viewport/viewport.hpp` gained no Vulkan types) | PASS |
| `format` | applied |
| `tidy` | PASS (after fixing 5 findings: C-array, designated initializers, nested conditional) |
| Validation layer during all auto runs (device switches, 10 viewport rebuilds, option runs) | no warnings or errors |

## Device enumeration (Phase 2)

Startup log: `Device 0: AMD Radeon Graphics (RADV RENOIR) (api 1.4, 0000:07:00.0)`,
`Device 1: AMD Radeon RX 6800M (RADV NAVI22) (api 1.4, 0000:03:00.0)`,
`Device 2: llvmpipe (LLVM 21.1.8, 256 bits) (api 1.4, no pci)` — PCI identity from
`VK_EXT_pci_bus_info`, UUID from `VkPhysicalDeviceIDProperties`.

## US1: renderer backend and device (Auto)

`RTX_VIEWER_SWITCH_TEST=4` on `tests/data/cube.obj`: four alternating switches through the
generalized `SwitchRequest` path, each logged as `Backend switched to <backend> on AMD Radeon
RX 6800M (RADV NAVI22) (1 objects re-added) in 0.006–0.012 s, RSS 135–139 MB`; frame dump
after the switches identical to the plain dump (`max_channel_diff: 0`).

## US2: viewport device (Auto)

| Check | Result |
|-------|--------|
| `--viewport-gpu "Radeon Graphics"` dump vs default dump (SC-004) | `within_tolerance: 1.00000`, `max_channel_diff: 0` — PASS |
| `RTX_VIEWER_VIEWPORT_SWITCH_TEST=10` on `cube.obj` | 10 × `Viewport moved to …` in 0.005–0.013 s, RSS 135→138 MB (flat after the first two) |
| `RTX_VIEWER_VIEWPORT_SWITCH_TEST=10` on the 999 698-triangle sphere (SC-002, SC-003) | 10 × `Viewport moved to …` in 0.004–0.021 s (≤ 2 s), RSS 136→139 MB, dump correct |
| `RTX_VIEWER_SWITCH_TEST=4` + `RTX_VIEWER_VIEWPORT_SWITCH_TEST=4` together | renderer switches first, then viewport rebuilds; dump identical to the reference |
| `--viewport-gpu llvm` | viewport on llvmpipe (`Viewport device: llvmpipe (LLVM 21.1.8, 256 bits) (option)`) |

Two defects found and fixed during T017:

- `UiState::viewportDevices` is a span; filling it from the by-value `presentDevices()` left it
  dangling → the list is cached in `Application::viewportDevices_`.
- `ImGui_ImplVulkan_Shutdown()` clears the main viewport's platform handle
  (`ImGui::DestroyPlatformWindows`), after which the GLFW backend asserted in
  `glfwGetWindowAttrib` → `VulkanViewport::setDevice` restores the handle after each rebuild.

## US3: startup options (Auto, SC-005)

| Run | Log |
|-----|-----|
| `--gpu "RX 6800M"` | `Renderer device: AMD Radeon RX 6800M (RADV NAVI22) (option)` |
| `--gpu Radeon` | `'Radeon' matches several devices: AMD Radeon Graphics (RADV RENOIR), AMD Radeon RX 6800M (RADV NAVI22)` + default |
| `--gpu nvidia` | `No device matches 'nvidia'` + default |
| `--gpu "Radeon Graphics"` | `AMD Radeon Graphics (RADV RENOIR) cannot be used for rendering: Integrated GPU; Missing VK_KHR_acceleration_structure; Missing VK_KHR_ray_tracing_pipeline` + default |
| `--gpu=llvm` | `llvmpipe (LLVM 21.1.8, 256 bits) cannot be used for rendering: CPU / software device` + default |
| `--viewport-gpu nvidia` | `No device matches 'nvidia'` + default viewport device |
| `RTX_VIEWER_GPU="RX 6800M" RTX_VIEWER_VIEWPORT_GPU="Radeon Graphics"` | both `(option)` |
| bare `--gpu` as last argument | `error: --gpu needs a value`, usage, exit 2 |
| `--help` | lists `--backend`, `--gpu`, `--viewport-gpu` and the environment variables |

Every message is also shown in the Messages panel.

## Manual scenarios

| # | Mode | Result | Notes |
|---|------|--------|-------|
| 1–8 | Manual | PASS | run by the user on 2026-11-19 after two UI fixes: the Renderer and Viewport device lists shared ImGui ids (device selection in the Viewport section did not work, commit 4ac9e45), and the reason tooltip now also shows over the disabled radio itself (commit 8c9fd54) |
