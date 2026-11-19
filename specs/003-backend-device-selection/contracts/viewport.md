# Contract: Viewport additions

Header: `src/viewport/viewport.hpp` (no GPU API types). Everything from feature 001's viewport
contract stays.

```cpp
class Viewport {
public:
    // ... feature 001 ...

    // Devices that can present to this window, evaluated with the presentation requirements
    // (requireDiscrete = false) plus a surface-support check; reason "Cannot present to the
    // window" for devices that cannot. Enumeration order of the API; stable between calls.
    [[nodiscard]] virtual std::vector<render::DeviceCandidate> presentDevices() const = 0;

    // Id of the device presentation currently runs on.
    [[nodiscard]] virtual std::uint32_t presentDeviceId() const = 0;

    // Rebuilds presentation (logical device, swapchain, UI renderer backend, frame buffers) on
    // `deviceId`. MUST be called outside a frame (after endFrame, before beginFrame). The window,
    // its size and the UI context (dock layout) are kept. On failure the previous device is
    // restored and the error returned; if restoring fails too, the error is returned with
    // `fatal = true` and the viewport is unusable (the application exits).
    struct SetDeviceError { core::Error error; bool fatal; };
    [[nodiscard]] virtual std::expected<void, SetDeviceError> setDevice(std::uint32_t deviceId) = 0;
};

// src/viewport/vulkan/vulkan_viewport.hpp
[[nodiscard]] render::BackendRequirements presentationRequirements();  // requireDiscrete = false
```

## Rules

1. After `setDevice`, the previously uploaded frame is gone; the application renders and uploads
   a new frame on the next frame (spec FR-009: image visible within one frame).
2. `setDevice(presentDeviceId())` is a no-op returning success.
3. The frame format and the 1:1 presentation of feature 001 are unchanged; the swapchain format
   is chosen again for the new device (UNORM preferred, sRGB compensated).
4. Name of the presentation backend: `"Vulkan"`; the viewport is the only implementation.
