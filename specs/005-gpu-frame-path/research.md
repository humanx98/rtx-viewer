# Research: GPU-to-GPU Frame Path

Facts verified on the dev machine (RX 6800M, RADV / Mesa 26.0.8, ROCm/HIP 7.16 via TheRock,
HIPRT 3.2.0) unless stated otherwise.

## R1. Sharing memory between two Vulkan logical devices on one GPU

The viewport's device and the Vulkan renderer's device are two `VkDevice`s of the same
`VkPhysicalDevice` under one `VkInstance` (constitution III). RADV on this GPU offers
`VK_KHR_external_memory_fd` (opaque fd), `VK_EXT_external_memory_dma_buf`,
`VK_KHR_external_semaphore_fd`, `VK_KHR_external_fence_fd`, timeline semaphores (core 1.2);
the instance is 1.3 so the capability queries are core.

**Decision**: the viewport allocates the shared frame memory as exportable
(`VkExportMemoryAllocateInfo`, handle type OPAQUE_FD, dedicated allocation) through a VMA custom
pool (`VmaPoolCreateInfo::pMemoryAllocateNext`, VMA 3.x supports it) and exports one fd per
importer with `vkGetMemoryFdKHR`. The Vulkan renderer creates a buffer with
`VkExternalMemoryBufferCreateInfo`, allocates with `VkImportMemoryFdInfoKHR` + dedicated info
and binds it; this import bypasses VMA (VMA cannot import memory) — recorded in Complexity
Tracking. Same physical device ⇒ the exporter's memory type index is used for the import
(the opaque-fd rule); the self-check verifies it. Buffers are written through the renderer's
device address / storage buffer exactly as the current output buffer, so the shaders do not
change.

**Alternatives**: `VK_EXT_external_memory_host` (host memory mapped into both devices:
would keep the frame in system memory — the slow path we are removing); one shared
`VkDevice` for renderer and viewport (violates III and the per-backend device independence).

## R2. Sharing memory between HIP and Vulkan on one GPU

HIP (hipew / Orochi expose them) has `hipImportExternalMemory` with
`hipExternalMemoryHandleTypeOpaqueFd`, `hipExternalMemoryGetMappedBuffer` (device pointer) and
`hipDestroyExternalMemory`. On Linux/ROCm the opaque fd is handled like a dma-buf. The HIPRT
renderer writes its `float4* output` through that pointer; the kernel is unchanged.

**Decision**: export from the viewport with OPAQUE_FD first; if `hipImportExternalMemory`
rejects it, re-export with `VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT`
(`VK_EXT_external_memory_dma_buf`) and import that fd as HIP opaque fd. The self-check tries
the two in this order and records which one worked (`via opaque fd` / `via dma-buf`). The
dedicated allocation guarantees offset 0 and an exact size for `hipExternalMemoryBufferDesc`.

## R3. Semaphores across devices and APIs

- Vulkan ↔ Vulkan: the viewport creates two timeline semaphores with
  `VkExportSemaphoreCreateInfo` (OPAQUE_FD; RADV backs them with drm syncobjs) and exports
  them with `vkGetSemaphoreFdKHR`; the renderer imports with `vkImportSemaphoreFdKHR`
  (permanent import). Both devices enable the `timelineSemaphore` feature.
- HIP ↔ Vulkan: `hipImportExternalSemaphore` with `hipExternalSemaphoreHandleTypeTimelineSemaphoreFd`
  (= 9 in HIP 7.16 and in hipew), `hipWaitExternalSemaphoresAsync` /
  `hipSignalExternalSemaphoresAsync` with `params.fence.value`, on the renderer's stream.
- Two timelines: `renderDone` (renderer signals frame number N after writing frame N; the
  viewport's present submit waits for ≥ N) and `readDone` (the viewport signals N after the
  submit that read frame N; the renderer waits for ≥ N − k before writing frame N + 1 into the
  same slot, k = frames in flight − 1 … see R5). Frame numbers are monotonically increasing
  per shared-frame generation; a re-created shared frame starts new semaphores.

**Decision**: timeline semaphores for both pairs; binary semaphores are not used (reuse rules
and the HIP side make them fragile). If the HIP timeline import fails on a machine, the
semaphore level is simply unavailable there (reason from the self-check) and the buffer level
works with the CPU wait.

## R4. Ordering without a shared semaphore (level 1 only)

The renderer already waits for its own fence inside `render()` (and for the HIP stop event),
so the write is complete and visible device-wide when `render()` returns; the viewport's read
is submitted later in the same iteration. The remaining hazard is write-after-read: the
viewport's previous submit may still read the shared buffer when the next `render()` writes
it. **Decision**: with level 2 off the viewport exposes `waitForFrameReads()` (CPU wait on the
fence of its last submit), called by the application before `render()`. This serialises the
GPU per iteration but removes both copies.

## R5. Frames in flight (level 3)

**Decision**: two shared frames (slots 0/1) and the same two timelines. Iteration N: the
renderer writes slot N % 2 after waiting `readDone ≥ N − 2` (that slot's previous read), and
signals `renderDone = N` without a CPU wait; the viewport presents slot (N − 1) % 2 waiting
`renderDone ≥ N − 1` and signals `readDone = N − 1`. The frame shown lags one iteration. The
trace time reported for iteration N is that of frame N − 1 (its timestamps / events are
complete); `RenderResult` carries the slot and frame number instead of CPU pixels. Draining:
before any renderer / device / size change the application presents the pending frame (or
discards it) and waits `renderDone` and `readDone` on the CPU (`vkWaitSemaphores` with a
timeout). Level 3 requires level 2 because the CPU never waits for the render in this mode.

## R6. Self-checks (FR-007)

**Decision**: the checks run in the application through the backend-neutral interfaces, after
a renderer is created or a device changes, when `sameDevice(rendererDevice, viewportDevice)`:

1. *Shared buffer*: the viewport creates a 32×32 shared frame, exports it, the renderer
   attaches it; the renderer renders the current scene at 32×32 through the shared frame; the
   viewport reads the shared buffer back on the CPU (its own small readback) and the
   application compares it byte-for-byte with a 32×32 CPU-path render of the same camera and
   scene. Any API failure, mismatch or > 1 s ⇒ `unavailable`, reason from the failing step.
2. *Shared semaphore*: same frame, but the renderer signals `renderDone` and the viewport waits
   for it on the GPU before its read-back copy, and the CPU waits for the read-back fence with a
   1 s timeout; the application also waits `renderDone` on the CPU with `vkWaitSemaphores`
   (1 s). Timeout or mismatch ⇒ `unavailable (timeout | check failed)`.
3. *Frames in flight*: available when 1 and 2 are; no separate probe (it reuses the same
   primitives); a runtime failure drops the level (FR-008).

The probe frame is destroyed afterwards; the real shared frame is created at the viewport's
size on the first frame. Results are cached per (backend, renderer device, viewport device)
until one of them changes.

## R7. Interface changes without GPU types

Fds are plain integers, so the shared headers stay API-free:

- `render/renderer.hpp`: `struct SharedFrameHandle { int memoryFd; HandleKind kind
  (OpaqueFd | DmaBuf); std::uint64_t bytes; Extent2D extent; std::uint32_t slot; int
  renderDoneFd; int readDoneFd; }` (semaphore fds −1 when level 2 is off), `Renderer::
  attachSharedFrame(slots)` / `detachSharedFrame()`, `Renderer::render(camera, extent,
  const FrameSync*)` where `FrameSync { std::uint64_t frameNumber; std::uint32_t slot; bool
  gpuSync; bool pipelined; }`; `RenderResult` gains `std::uint32_t slot` and `bool onGpu`
  (pixels empty when the frame stayed on the GPU).
- `viewport/viewport.hpp`: `createSharedFrames(extent, count, exportSemaphores) →
  std::vector<SharedFrameHandle>` (fresh fds per call), `destroySharedFrames()`,
  `presentSharedFrame(slot, frameNumber, gpuSync)`, `waitForFrameReads()`,
  `readbackSharedFrame(slot) → std::vector<glm::vec4>` (dump and self-check),
  `interopSupport()` (whether the device offers export of memory and semaphores).
- Ownership: the viewport owns memory and semaphores; the importer owns its imported handles
  and closes its fds after import; `detachSharedFrame()` releases imports before the viewport
  destroys the frame (the application orders the calls).

## R8. Where the copies go

Vulkan backends: on the GPU path `FrameTargets` binds the imported buffer as the output
(same usage flags) and skips the readback copy and the host barrier; the timestamp pair stays
around the dispatch. HIPRT: `FrameParams::output` points at the mapped external pointer and
the `hipMemcpyDtoH` is skipped. Both keep their CPU-path objects so a toggle back is instant.

## R9. Constitution

Principle III says "A Renderer and the Viewport MUST NOT share GPU resources" and, two
bullets later, reserves this feature as optional with the CPU path as fallback and outside the
measured time. **Decision**: amend III (version 1.3.0, MINOR) to: resources shared between a
renderer and the viewport are exactly the frame memory and the handover semaphores of the
optional GPU path; the CPU path remains mandatory and the default when the path is
unavailable; the GPU path is excluded from the measured render time. Also note that imported
external memory is bound directly (not through VMA). Done with `/speckit-constitution` as the
first task.
