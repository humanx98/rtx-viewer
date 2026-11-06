# Contract: Viewport

Header: `src/viewport/viewport.hpp` (no GPU API types). Single implementation:
`src/viewport/vulkan/` (GLFW window + Vulkan swapchain + Dear ImGui docking).

## Interface

```cpp
namespace rtx::viewport {

class Viewport {
public:
    virtual ~Viewport() = default;

    // False once the user closed the window.
    [[nodiscard]] virtual bool isOpen() const = 0;

    // Polls window events and starts an ImGui frame. Returns false when the frame must be
    // skipped (e.g. minimized window); the caller then just loops.
    [[nodiscard]] virtual bool beginFrame() = 0;

    // Copies an RGBA32F frame into the viewport's own RGBA32F GPU buffer (4 floats per pixel),
    // recreating it when the extent changes. Must be called between beginFrame and endFrame.
    // The data is copied; `frame` may be invalidated afterwards.
    [[nodiscard]] virtual std::expected<void, core::Error>
    uploadFrame(const render::FrameView& frame) = 0;

    // Draws the last uploaded frame at 1:1 pixel size at the cursor position of the current
    // ImGui window (reserves the space and registers a draw callback). Does nothing if no frame
    // has been uploaded yet.
    virtual void drawFrame() = 0;

    // Renders ImGui (including the frame texture) and presents to the window surface.
    [[nodiscard]] virtual std::expected<void, core::Error> endFrame() = 0;

    // Name of the GPU used for presentation (for diagnostics).
    [[nodiscard]] virtual std::string_view presentDeviceName() const = 0;
};

[[nodiscard]] std::expected<std::unique_ptr<Viewport>, core::Error>
createVulkanViewport(const render::vulkan_common::VulkanInstance& instance,
                     std::optional<std::uint32_t> preferredDeviceId);

}  // namespace rtx::viewport
```

The interface uses no Vulkan or ImGui types.

## Behavioural rules

1. **Own device**: creates its own logical device on `preferredDeviceId` if that device can
   present to the window surface; otherwise on the first device that can. Shares no GPU objects
   with any renderer.
2. **Frame format**: the upload target is a GPU buffer of RGBA32F texels (`vec4`, 16 bytes per
   pixel, row-major, top row first) — not an image. Data is copied byte-for-byte (no conversion,
   no quantization). The presenting fragment shader reads texel `(x, y)` directly, 1:1, with no
   sampler or filtering.
3. **Shader resources**: viewport shaders reach every buffer (the frame buffer) through a buffer
   device address held in the viewport's own uniform buffer (`ViewportUniforms`: frame address,
   frame extent, panel origin, sRGB-compensation flag). This uniform buffer is separate from any
   renderer's uniform buffer.
4. **Surface format**: chosen from the formats the surface reports, preferring UNORM
   (`B8G8R8A8_UNORM`, `R8G8B8A8_UNORM`, `A2B10G10R10_UNORM_PACK32`), otherwise the first reported.
   Never fails because a particular format is missing.
5. **sRGB compensation**: if the chosen surface format is `*_SRGB`, the presenting fragment
   shader applies the sRGB→linear curve to each texel before output, so a frame value 0.5
   appears as ~128/255 on screen in both cases. This is the only place where frame values are
   converted.
6. **Resize / minimize**: swapchain is recreated on resize or out-of-date; a zero-size
   (minimized) window skips frames without errors.
7. **Timing**: nothing the viewport does is part of the renderer's measured GPU time.
8. **Debug switch**: in debug builds, `RTX_VIEWER_PREFER_SRGB=1` makes the viewport prefer an
   `*_SRGB` surface format when the surface offers one, to validate rule 5 (quickstart #13).
