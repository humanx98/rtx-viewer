# Data Model: Windows Support

## NativeHandle (`core/native_handle.hpp`)

| Field | Type | Meaning |
|-------|------|---------|
| `value` | `std::intptr_t` | file descriptor on Linux, `HANDLE` value on Windows; `-1` = none |

Rules: a plain value without a destructor, so ownership is stated by the interface that passes it.
Exactly one of two things ends its life: `closeNativeHandle` (not imported) or
`releaseImportedHandle` (imported successfully). Both reset it to `-1`, so a second call does nothing.

## HandleKind (`render/renderer.hpp`)

`OpaqueFd`, `DmaBuf` (Linux), `OpaqueWin32` (Windows). `platformHandleKinds()` returns the kinds to
try in order: Linux `OpaqueFd`, `DmaBuf`; Windows `OpaqueWin32`. `handleKindName()` returns
`opaque fd`, `dma-buf`, `opaque win32`.

## SharedFrameHandle (`render/renderer.hpp`)

`memory`, `renderDone`, `readDone` are `NativeHandle` (formerly `memoryFd`, `renderDoneFd`,
`readDoneFd`). The other fields do not change. Semaphore handles are present on the first slot only.

## DeviceIdentity (`render/device_info.hpp`)

| Field | Type | Source |
|-------|------|--------|
| `luid` (new) | `std::optional<std::array<std::uint8_t, 8>>` | Vulkan when it reports a valid one; HIP when not all zero |
| `pci` | optional address | unchanged |
| `uuid` | 16 bytes | unchanged |

Same device: equal LUIDs when both are known; else equal PCI addresses when both are known; else
equal non-zero UUIDs; else equal names.
