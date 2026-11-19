# Contract: Registry generalisation and application wiring

## `render/backend_registry.hpp` (pure CPU, unit tested)

```cpp
enum class BackendId : std::uint8_t { VulkanRtPipeline, VulkanRayQuery
#ifdef RTX_HAVE_HIPRT
    , Hiprt
#endif
};
inline constexpr std::size_t kBackendCount = /* 2 or 3 */;

struct BackendDescriptor { BackendId id; std::string_view name, cliId; BackendRequirements requirements;
                           std::string_view preparationText; };   // "" for Vulkan backends

struct BackendDeviceList { BackendId id; std::vector<DeviceInfo> devices; std::string unavailableReason; };

// One entry per known backend in list order. Lists missing from `lists` count as unavailable
// with reason "No devices".
[[nodiscard]] std::vector<BackendAvailability> evaluateBackends(std::span<const BackendDeviceList> lists);

// Preferred backend if its list has a selectable device, else first backend in list order with
// one; the chosen device is pickDefaultDevice() of that list. Error lists every backend's reason.
[[nodiscard]] std::expected<StartupChoice, core::Error>
chooseStartupBackend(std::span<const BackendDeviceList> lists, std::optional<BackendId> preferred);
```

`parseBackendId("hiprt")` → `BackendId::Hiprt` only when compiled in.

## `app/backends.hpp`

```cpp
// All lists, in backend order, computed once at startup: Vulkan backends share the instance's
// device list; HIPRT's comes from hiprt::enumerateHipDevices() (error → unavailableReason).
[[nodiscard]] std::vector<render::BackendDeviceList>
enumerateBackendDeviceLists(const render::vulkan_common::VulkanInstance& instance);

// Unchanged signature; the HIPRT case ignores `instance`.
[[nodiscard]] std::expected<std::unique_ptr<render::Renderer>, core::Error>
createRenderer(render::BackendId, const render::vulkan_common::VulkanInstance&, std::uint32_t deviceId);
```

`enumerateRendererDevices(backend, instance)` of feature 003 becomes a lookup into the cached
lists (`Application::deviceLists_`).

## Application behaviour

- Startup: `deviceLists_ = enumerateBackendDeviceLists(*instance_)`; `backends_ =
  evaluateBackends(deviceLists_)`; `chooseStartupBackend(deviceLists_, preferred)`; the rest of
  003's startup (device option, viewport) unchanged. Log one line per HIP device: `HIP device
  <n>: <name> (<pci>)` or the unavailable reason.
- Switch to HIPRT: the candidate device is `defaultDeviceFor(evaluateDevices(hiprt list),
  currentRendererDevice())` (PCI match, FR-006). Overlay text: `preparationText` when non-empty
  and `!kernelCacheWarm()`, else `Switching to <backend> on <device>…`. Creation failure →
  feature 002 handling (`Failed to switch to HIPRT on <device>: <reason>`, previous restored).
- `RTX_VIEWER_SWITCH_TEST=<n>` cycles through every supported backend in list order (so a run
  with HIPRT available alternates RT → RQ → HIPRT → RT …) instead of toggling two.
- Stats, device lists, viewport: unchanged (feature 003).
