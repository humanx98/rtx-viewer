# Contract: Platform Interfaces

Each interface is one header plus one source file per platform, selected in `src/CMakeLists.txt`.

## `core/native_handle.hpp`, `core/process.hpp`

- `closeNativeHandle(h)`: closes a valid handle and resets it; does nothing for an empty one.
- `releaseImportedHandle(h)`: call after a successful import. Linux: only resets it, because the
  importing API owns the descriptor now. Windows: closes it, because an import does not take NT handles.
- `executableDirectory()`: directory of the running executable, empty on failure.
- `residentMemoryMb()`: resident memory of the process, 0 when unknown.

## `render/vulkan_common/external_handles.hpp` (internal, Vulkan types)

- Names of the extensions for external memory and semaphores on this platform.
- `exportMemoryHandle`, `exportSemaphoreHandle`: a new handle owned by the caller, or an error that
  names the Vulkan function.
- `allocateImportedMemory(…, handle, kind, allocateInfo)`, `importSemaphoreHandle(…)`: consume the
  handle on success and leave it untouched on failure.
- `importableMemoryTypes(…)`: memory types allowed for the handle; no restriction for opaque kinds.

## `render/hiprt/hip_platform.hpp` (internal, HIP types)

- `hipLibraries()`, `hiprtcLibraries()`: null-terminated candidate lists, the configured path first.
- `prepareHipLibraries()`: makes the dependencies of the configured libraries loadable.
- `externalMemoryDesc(handle, bytes)`; `externalSemaphoreDescs(handle)`: descriptors to try in order
  (timeline type first, then the opaque type).

## Behaviour kept from feature 005

Levels, reasons, options and log lines do not change. New texts are only `opaque win32` as the kind,
and the names of the Windows extensions and functions in reasons.
