# Research: Windows Support

Facts marked *measured* were checked on the development machine on 2026-12-23: Windows 11,
Radeon RX 6800M + integrated Radeon, AMD driver 26.10.1, Vulkan SDK 1.4.370, Visual Studio 2026
(MSVC 14.51), CMake 4.3, HIP 7.15 (TheRock distribution).

## R1. Compiler on Windows

- **Decision**: MSVC 19.50+ for x64. Configuration fails with a hint when another compiler is found.
- **Rationale**: HIPRT and Orochi support MSVC in their own builds. The HIP compiler is not needed:
  kernels are compiled at run time by hiprtc, and the host code only loads the HIP libraries. Without
  a developer prompt CMake picks another compiler from `PATH` (here LLVM), which would be an untested
  combination, so this case needs an explicit message.
- **Alternatives considered**: clang-cl (GCC-like warnings, but a second toolchain to support);
  MinGW (not supported by the HIP headers and SDK libraries).

## R2. Warnings

- **Decision**: `/W4 /WX /permissive-` plus single warnings that are off by default (lossy
  conversion, virtual destructor) for project targets; `/external:W0` for third-party headers; `/W0` for third-party
  sources.
- **Rationale**: `/W4` already covers shadowing and most of `-Wall -Wextra`. The rest of the GCC set is
  off by default and is enabled one by one. MSVC has no counterpart of `-Wold-style-cast`, and its
  C4365 (`-Wsign-conversion`) fires inside standard library templates even with `/external:W0`, so it
  is not enabled; Linux builds still find both.

## R3. Text encoding

- **Decision**: compile with `/utf-8` and embed a manifest that sets the UTF-8 active code page in
  the viewer and in the unit tests.
- **Rationale**: with this manifest `argv`, `getenv`, `std::filesystem::path(const char*)`,
  `path::string()`, `LoadLibraryA` and the paths HIPRT receives are all UTF-8, as on Linux. No shared
  source line has to change. It needs Windows 10 1903 or later; the target is Windows 11.
- **Alternatives considered**: `wmain` and `path::u8string()` everywhere (touches every call site and
  still fails inside HIPRT, which uses narrow strings).

## R4. Handles for the GPU frame path

- **Decision**: opaque Win32 NT handles (`OPAQUE_WIN32`) for memory and timeline semaphores.
- **Rationale**: *measured*: the driver offers `VK_KHR_external_memory_win32` and
  `VK_KHR_external_semaphore_win32`; HIP has matching types (`OpaqueWin32`,
  `TimelineSemaphoreWin32`). The self-checks of feature 005 decide at run time what works.
- **Ownership differs**: importing a file descriptor transfers it to the driver; importing an NT
  handle does not, and the application must still close it. One function, `releaseImportedHandle`,
  covers this: it forgets the descriptor on Linux and closes the handle on Windows.
- **Alternatives considered**: KMT handles (no ownership, but legacy and without timeline
  semaphores); D3D12 resources (a new API without a benefit here).

## R5. Matching devices between APIs

- **Decision**: add the LUID to the device identity and compare it first, before the PCI address.
- **Rationale**: *measured*: the AMD driver on Windows does not offer `VK_EXT_pci_bus_info`, so
  Vulkan devices have no PCI address there, and the UUIDs of Vulkan and HIP use different formats.
  Both APIs report the same LUID (`000d0100 00000000` for the RX 6800M). On Linux Vulkan reports no
  valid LUID, so the comparison continues with the PCI address as before.

## R6. HIP on Windows

- **Decision**: look for `bin/amdhip64_<n>.dll` and `bin/hiprtc<version>.dll` under `HIP_PATH`, take
  the highest version, and store the full paths in the build. At run time load these files with a
  search path that includes their own directory.
- **Rationale**: the library names carry versions on Windows and the libraries depend on others in
  the same directory (`amd_comgr.dll`), which a plain load by path does not search. The driver also
  installs a HIP runtime in `System32`; the one the build was configured with is preferred, so that
  the runtime and hiprtc come from the same release.

## R7. Smaller differences

| Topic | Decision |
|-------|----------|
| Executable directory, memory use | `/proc` on Linux; `GetModuleFileNameW`, `K32GetProcessMemoryInfo` on Windows |
| String literal length limit of MSVC | the embedding script splits the text into several literals |
| Line endings | `.gitattributes`: LF in the repository; shell scripts always LF in the working tree |
| Python for the comparison self-test | `python` on Windows (`python3` may be the Store placeholder), `python3` on Linux |
| Developer prompt | needed to configure and build, not to run |

## R8. Ray query pipeline on AMD's Windows driver

- **Decision**: on the proprietary AMD driver (`VK_DRIVER_ID_AMD_PROPRIETARY`) the descriptor set
  layout of the ray query pipeline reserves binding 1 for an acceleration structure with
  `descriptorCount = 0`. Other drivers get the layout as before.
- **Rationale**: *measured* with a standalone program on driver 26.10.1:
  `vkCreateComputePipelines` returns `VK_ERROR_UNKNOWN` for any shader that uses ray queries when no
  binding of the pipeline layout has the acceleration structure type. The shader passes `spirv-val`,
  takes the TLAS from its device address and needs no such binding. A binding with count 0 is enough,
  so the uniform buffer stays the only descriptor.
- **Alternatives considered**: passing the TLAS as a descriptor (changes the shared resource rule
  and the shader for one driver).

## R9. Opening a model that another program has open

- **Decision**: on Windows the file is read through `std::ifstream` and `rapidobj::ParseStream`
  (`obj_parse_windows.cpp`); Linux keeps `rapidobj::ParseFile`.
- **Rationale**: `ParseFile` calls `CreateFile` with share mode 0. It fails with
  `ERROR_SHARING_VIOLATION` while any other program, a second viewer included, has the model open.
  Found when parallel runs lost a model at random. *Measured* cost of the stream: 0.11 s instead of
  0.05 s for lucy (449k triangles), 0.15 s instead of 0.05 s for 1M triangles.
- **Alternatives considered**: changing the submodule (not wanted), retrying `ParseFile` (does not
  help while an editor keeps the file open).

## R10. HIPRT version on Windows

- **Decision**: Windows uses the same pinned HIPRT as Linux, 3.2.0 (`3.2.0.ceba893`).
- **Rationale**: the owner remembers that a recent HIPRT once failed on Windows for an unknown reason
  and that a 2.5 release was the last one that worked. The failure did not appear here with HIP 7.15
  on the RX 6800M: kernels compile, 90 builds of lucy with three build qualities gave the same hits,
  and the viewer passes the checks in [validation.md](validation.md). Other HIP runtimes, such as the
  one installed by the display driver, and other GPUs were not tried.
- **Alternatives considered**: HIPRT 2.5 on Windows only. It needs a second submodule and possibly
  changes in `src/render/hiprt` for its API. It stays the fallback if 3.2.0 fails and the cause cannot
  be fixed simply; ask the owner first.
