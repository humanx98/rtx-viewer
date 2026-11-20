# Data Model: GPU-to-GPU Frame Path

## Pure types (`render/frame_path.hpp`, library `rtx_render_api`, unit tested)

| Type | Fields | Rules |
|------|--------|-------|
| `InteropLevel` | `SharedBuffer`, `SharedSemaphore`, `FramesInFlight` | ordered; a level is effective only when every lower level is effective |
| `LevelAvailability` | `bool available; std::string reason` | reason empty when available; otherwise one of `different GPUs`, `unsupported`, `setup failed: …`, `check failed: …`, `timeout`, `failed: …` (runtime), `forced by option` |
| `InteropAvailability` | `LevelAvailability buffer, semaphore, pipeline; std::string bufferVia` (`opaque fd` / `dma-buf`) | from the self-checks (R6); `pipeline.available = buffer && semaphore` |
| `FramePathOptions` | `enum class PathOpt { Auto, Cpu, Gpu } path; enum class SyncOpt { Auto, Cpu, Semaphore } sync; std::uint32_t framesInFlight{1}` | from `--frame-path`, `--frame-sync`, `--frames-in-flight` / env; `Gpu`, `Semaphore`, `2` are *required* values |
| `InteropUserState` | `bool buffer{true}, semaphore{true}, pipeline{false}` | the three checkboxes |
| `FrameConfiguration` | `bool onGpu; bool gpuSync; std::uint32_t framesInFlight; std::string pathReason, syncReason, pipelineReason` | the effective triple; `onGpu ⇒ sameGpu && buffer available && user.buffer && path != Cpu`; `gpuSync ⇒ onGpu && semaphore available && user.semaphore && sync != Cpu`; `framesInFlight = 2 ⇒ gpuSync && user.pipeline && option ≠ 1` |
| `decideFramePath(bool sameGpu, const InteropAvailability&, const InteropUserState&, const FramePathOptions&) → FrameConfiguration` | | pure; reasons name the deciding factor in this order: option forced → different GPUs → unavailable (check reason) → turned off by the user |
| `requiredLevelMissing(const FramePathOptions&, const FrameConfiguration&) → std::optional<std::string>` | | the startup error text when a required option could not be met (`--frame-path gpu requested but …`) |

## Handles (`render/renderer.hpp`, plain data)

```text
struct SharedFrameHandle {
    int memoryFd{-1};            // one fd per importer, owned by the receiver after attach
    HandleKind kind;             // OpaqueFd | DmaBuf
    std::uint64_t bytes{0};
    Extent2D extent;
    std::uint32_t slot{0};       // 0 or 1
    int renderDoneFd{-1};        // timeline semaphore fds; -1 when gpuSync is off
    int readDoneFd{-1};
};
struct FrameSync { std::uint64_t frameNumber; std::uint32_t slot; bool gpuSync; bool pipelined; };
RenderResult gains: bool onGpu; std::uint32_t slot; std::uint64_t frameNumber;
                    (pixels empty when onGpu)
```

## Runtime objects

| Object | Owner | Content |
|--------|-------|---------|
| `SharedFrameSet` (viewport, `viewport/vulkan/shared_frame.hpp/.cpp`) | `PresentDevice` | 1–2 exportable buffers (VMA export pool, dedicated), their fds per export, two timeline semaphores (`renderDone`, `readDone`) with export, the read-back buffer for probes/dumps, generation counter |
| `ImportedFrame` (Vulkan renderers, `render/vulkan_common/imported_frame.hpp/.cpp`) | `FrameTargets` | imported `VkDeviceMemory` + `VkBuffer` per slot, imported timeline semaphores |
| `HipImportedFrame` (HIPRT, inside `hiprt_renderer.cpp`) | `HiprtRenderer` | `hipExternalMemory_t` + mapped pointer per slot, `hipExternalSemaphore_t` ×2 |
| `FramePathController` (`app/frame_path.hpp/.cpp`) | `Application` | availability cache per (backend, renderer device, viewport device), user state, options, current `FrameConfiguration`, frame counter, pending-frame bookkeeping for frames in flight, drain / re-decide logic, self-check driver |

## State transitions

- `Idle` frame with `onGpu`: (frames in flight 1) `waitForFrameReads()` if `!gpuSync` →
  `render(camera, extent, sync)` → `presentSharedFrame(slot, N, gpuSync)`; (frames in flight 2)
  `render(N)` async → `presentSharedFrame((N−1) % 2, N−1, true)`.
- Any of: backend switch, renderer device change, viewport device change, viewport rebuild,
  frame-size change, user toggle, runtime failure → `drain()` (present or discard the pending
  frame, CPU-wait both timelines ≤ 1 s) → re-decide (self-checks when the device pair or the
  backend changed) → `(re)createSharedFrames` + `attachSharedFrame` or `detachSharedFrame`.
- Runtime failure on the GPU path → mark the level `failed: <reason>` for this configuration →
  drop one level → continue; logged once.

## UI (`ui/main_window.hpp`)

`UiState`: `InteropAvailability interop; InteropUserState interopState; FrameConfiguration
frameConfig; bool interopControlsEnabled; bool interopPossible` (same GPU). `UiActions`:
`std::optional<InteropUserState> requestedInteropState`.
