# Contract: Interop mechanics per pair

## Viewport side (Vulkan, `viewport/vulkan/shared_frame.*`)

- Device extensions added to the viewport's `VkDevice` when available: `VK_KHR_external_memory_fd`,
  `VK_KHR_external_semaphore_fd`, `VK_EXT_external_memory_dma_buf`; feature `timelineSemaphore`.
  `interopSupport()` reports what is enabled.
- Shared buffer: VMA custom pool with `pMemoryAllocateNext = VkExportMemoryAllocateInfo{OPAQUE_FD
  | DMA_BUF}` (both bits when dma-buf is supported), `VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT`,
  buffer created with `VkExternalMemoryBufferCreateInfo`, usage `STORAGE | SHADER_DEVICE_ADDRESS |
  TRANSFER_SRC | TRANSFER_DST`, device local. Export: `vkGetMemoryFdKHR` with the requested
  handle type.
- Semaphores: two `VkSemaphore` timeline (`VkSemaphoreTypeCreateInfo`), `VkExportSemaphoreCreateInfo
  {OPAQUE_FD}`; export `vkGetSemaphoreFdKHR` (one fd per importer, each a reference to the same
  syncobj).
- Present submit with gpuSync: `VkTimelineSemaphoreSubmitInfo` wait `renderDone >= N` at
  FRAGMENT_SHADER stage, signal `readDone = N` after the submit; without gpuSync: the submit does
  not wait, and `readDone` is signalled from the host (`vkSignalSemaphore`) right after the
  fence of that submit completes (at the next `waitForFrameReads()` or the next beginFrame
  fence wait).
- `waitRenderDone`: `vkWaitSemaphores` with the timeout.
- `readbackSharedFrame`: one-off command buffer copying the slot into a host-cached buffer,
  fence wait.
- The fragment shader reads the shared buffer by address exactly as the CPU-path frame buffer
  (`frameAddress` of the slot being drawn).

## Vulkan renderers (`render/vulkan_common/imported_frame.*`, `frame_targets.*`, `vulkan_renderer_base.*`)

- Device extensions when available: `VK_KHR_external_memory_fd`, `VK_KHR_external_semaphore_fd`,
  `VK_EXT_external_memory_dma_buf`; feature `timelineSemaphore`.
- Import: `VkBuffer` with `VkExternalMemoryBufferCreateInfo{kind}`, `vkAllocateMemory` with
  `VkImportMemoryFdInfoKHR{kind, fd}` + `VkMemoryDedicatedAllocateInfo{buffer}`, memory type =
  a type from `vkGetMemoryFdPropertiesKHR` (dma-buf) or the device-local type compatible with
  the buffer's requirements (opaque fd); bind; device address via `vkGetBufferDeviceAddress`.
  Semaphores: `vkCreateSemaphore` (timeline) + `vkImportSemaphoreFdKHR{OPAQUE_FD}`.
- `render(..., sync)`: output = imported slot buffer; no readback copy, no host barrier; a
  release-to-foreign barrier (`VK_QUEUE_FAMILY_EXTERNAL`) after the dispatch; submit with
  `VkTimelineSemaphoreSubmitInfo` (wait readDone, signal renderDone) when gpuSync; fence wait
  unless pipelined (timestamps are read when the fence is known complete).

## HIPRT renderer (`render/hiprt/hiprt_renderer.cpp`)

- Import: `oroImportExternalMemory{type OpaqueFd, handle.fd, size = bytes, flags 0}` →
  `oroExternalMemoryGetMappedBuffer{offset 0, size}`; semaphores:
  `oroImportExternalSemaphore{TimelineSemaphoreFd, fd}`.
- `render(..., sync)`: `FrameParams::output` = mapped pointer of the slot;
  `oroWaitExternalSemaphoresAsync(readDone, value N-1)` on the stream (gpuSync), events +
  launch, `oroSignalExternalSemaphoresAsync(renderDone, value N)`; `oroEventSynchronize(stop)`
  unless pipelined; no `hipMemcpyDtoH`.
- Detach: `oroDestroyExternalSemaphore`, `oroDestroyExternalMemory` after `oroStreamSynchronize`.

## Self-check sequence (application, `app/frame_path.cpp`)

```text
probe(level):
  frames = viewport.createSharedFrames(32x32, 1, level >= Semaphore, kind)      (≤ 1 s total)
  renderer.attachSharedFrame(frames)         → setup failed: <reason>
  ref    = renderer.render(camera, 32x32, nullptr).frame  (CPU path) copied
  res    = renderer.render(camera, 32x32, &FrameSync{1, 0, level >= Semaphore, false})
  if level >= Semaphore: viewport.waitRenderDone(1, 1 s) → timeout
  got    = viewport.readbackSharedFrame(0)
  compare ref == got byte-for-byte            → check failed: <n> texels differ
  renderer.detachSharedFrame(); viewport.destroySharedFrames()
kinds tried for the buffer level: OpaqueFd, then DmaBuf (when the viewport supports it)
```
