# Contract: Backend Registry (pure CPU)

Header: `src/render/backend_registry.hpp` (library `rtx_render_api`, no GPU API types).

```cpp
namespace rtx::render {

enum class BackendId : std::uint8_t { VulkanRtPipeline, VulkanRayQuery };

struct BackendDescriptor {
    BackendId id;
    std::string_view name;    // "Vulkan RT pipeline" | "Vulkan ray query"
    std::string_view cliId;   // "vulkan-rt" | "vulkan-rq"
    BackendRequirements requirements;
};

// Fixed order: VulkanRtPipeline, VulkanRayQuery.
[[nodiscard]] std::span<const BackendDescriptor> knownBackends() noexcept;
[[nodiscard]] const BackendDescriptor& backendDescriptor(BackendId id) noexcept;

struct BackendAvailability {
    BackendDescriptor backend;
    bool supported;
    std::string reason;  // empty when supported
};

// One entry per known backend, in list order, evaluated against a single device.
[[nodiscard]] std::vector<BackendAvailability> evaluateBackends(const DeviceInfo& device);

struct StartupChoice {
    BackendId backend;
    DeviceInfo device;
};

// Preferred backend first (if any device is selectable for it), then list order.
[[nodiscard]] std::expected<StartupChoice, core::Error>
chooseStartupBackend(std::span<const DeviceInfo> devices, std::optional<BackendId> preferred);

// Case-insensitive match of cliId; nullopt for unknown names.
[[nodiscard]] std::optional<BackendId> parseBackendId(std::string_view text) noexcept;

}  // namespace rtx::render
```

## Rules

1. `knownBackends()` is the single source of truth for names, ids and requirements; each Vulkan
   backend's public `requirements()` returns `backendDescriptor(id).requirements`.
2. `evaluateBackends` reuses `evaluateDevices` (feature 001) so the reasons are worded
   identically to the device policy (e.g. `Missing VK_KHR_ray_query`, `Integrated GPU`).
3. `chooseStartupBackend` never returns an integrated or CPU device (device policy) and never
   returns a backend without a selectable device. Its error message lists, for every backend,
   each device with its reason.
4. Every function is deterministic and free of I/O.

## Required unit tests (`tests/unit/backend_registry_tests.cpp`)

- list order and names; `backendDescriptor` round-trips ids.
- `evaluateBackends`: device with both capability sets → both supported; device lacking
  `RayQuery` → ray query unsupported with reason containing `VK_KHR_ray_query`; device lacking
  `RayTracingPipeline` → RT pipeline unsupported; integrated device → both unsupported with
  `Integrated GPU`.
- `chooseStartupBackend`: default order picks RT pipeline on a dual-capable dGPU; picks ray
  query when the only dGPU lacks the RT pipeline; preferred ray query honoured; preferred
  backend unsupported → falls back to default order; no capable device → `NoCapableDevice`
  listing both backends.
- `parseBackendId`: `vulkan-rt`, `VULKAN-RQ`, unknown → nullopt.
