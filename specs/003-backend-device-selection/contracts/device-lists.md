# Contract: Device Lists, Identity and Matching (pure CPU)

Headers: `src/render/device_info.hpp`, `src/render/device_selection.hpp` (library
`rtx_render_api`, no GPU API types); enumeration in `src/app/backends.hpp`.

```cpp
namespace rtx::render {

struct PciAddress { std::uint32_t domain, bus, device, function; auto operator<=>(const PciAddress&) const = default; };

struct DeviceIdentity {
    std::optional<PciAddress> pci;
    std::array<std::uint8_t, 16> uuid{};  // all zero = unknown
};
// DeviceInfo gains: DeviceIdentity identity;

[[nodiscard]] bool sameDevice(const DeviceInfo& a, const DeviceInfo& b) noexcept;

struct BackendRequirements {
    std::uint32_t minApiVersion{0};
    DeviceCapabilities required{};
    bool requireDiscrete{true};   // false for presentation
};

// Unchanged signature; honours requireDiscrete.
[[nodiscard]] std::vector<DeviceCandidate>
evaluateDevices(std::span<const DeviceInfo>, const BackendRequirements&);

enum class MatchError : std::uint8_t { None, Ambiguous };
// Case-insensitive substring of DeviceInfo::name; exactly one match required.
[[nodiscard]] std::expected<std::uint32_t, MatchError>
matchDevice(std::span<const DeviceInfo> devices, std::string_view needle);

// Same identity if selectable, else first selectable, else nullopt.
[[nodiscard]] std::optional<std::uint32_t>
defaultDeviceFor(std::span<const DeviceCandidate> candidates, const DeviceIdentity* current);

}  // namespace rtx::render

namespace rtx::app {
// Every physical device the backend's API reports, in its enumeration order.
[[nodiscard]] std::vector<render::DeviceInfo>
enumerateRendererDevices(render::BackendId, const render::vulkan_common::VulkanInstance&);
}
```

## Rules

1. Both Vulkan backends enumerate the instance's physical devices (same ids as feature 001);
   feature 004 adds HIP devices for HIPRT with `identity.pci` filled from HIP.
2. `matchDevice` returns `MatchError::None` when nothing matches and `Ambiguous` when more than
   one device matches; the needle is never trimmed or normalized beyond case folding.
3. `evaluateDevices` reasons are exact strings (data-model.md); the presentation reason
   `Cannot present to the window` is added by the viewport, not by this function.

## Required unit tests (`tests/unit/device_selection_tests.cpp`, extended)

- `sameDevice`: equal PCI → true even with different names; one side without PCI → UUID
  compared; both unknown → name compared.
- `evaluateDevices` with `requireDiscrete = false`: integrated and CPU devices selectable when
  capabilities match; with `true` they stay disabled with the existing reasons.
- `matchDevice`: `"6800"` → RX 6800M; `"radeon"` on the dev list → `Ambiguous`; `"nvidia"` →
  `None`; case-insensitive.
- `defaultDeviceFor`: same identity selectable → that id; same identity not selectable → first
  selectable; no selectable → nullopt; `current == nullptr` → first selectable.
