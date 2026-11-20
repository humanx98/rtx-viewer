# Contract: Renderer and Viewport interface additions (API-free headers)

## `render/renderer.hpp`

```cpp
enum class HandleKind : std::uint8_t { OpaqueFd, DmaBuf };
struct SharedFrameHandle { int memoryFd{-1}; HandleKind kind{HandleKind::OpaqueFd};
    std::uint64_t bytes{0}; Extent2D extent; std::uint32_t slot{0};
    int renderDoneFd{-1}; int readDoneFd{-1}; };
struct FrameSync { std::uint64_t frameNumber{0}; std::uint32_t slot{0}; bool gpuSync{false}; bool pipelined{false}; };

struct RenderResult { FrameView frame; double gpuTimeMs; bool onGpu{false};
                      std::uint32_t slot{0}; std::uint64_t frameNumber{0}; };

class Renderer {
    // Imports the shared frame slots (memory, and the two timelines when the fds are >= 0).
    // Takes ownership of the fds. Fails with Error{Interop, "<step> failed: <reason>"} and
    // leaves the renderer on the CPU path. Replaces a previous attachment.
    virtual std::expected<void, core::Error> attachSharedFrame(std::span<const SharedFrameHandle>) = 0;
    // Releases imports; the renderer is back on the CPU path. Must be called before the
    // viewport destroys the frames. Waits for the renderer's own work first.
    virtual void detachSharedFrame() = 0;
    // `sync == nullptr` → CPU path exactly as today. Otherwise writes slot `sync->slot`:
    //  - !gpuSync: waits for completion on the CPU (fence / event), returns onGpu = true,
    //    pixels empty, gpuTimeMs of this frame;
    //  - gpuSync && !pipelined: waits readDone >= frameNumber-1 on the GPU, signals
    //    renderDone = frameNumber, waits for completion on the CPU (for the timestamps);
    //  - gpuSync && pipelined: same without the CPU wait; gpuTimeMs is the previous frame's
    //    (0 for the first), the result's frameNumber is `sync->frameNumber`.
    virtual std::expected<RenderResult, core::Error>
    render(const CameraData&, Extent2D, const FrameSync* sync) = 0;
};
```

`core::ErrorCode` gains `Interop`.

## `viewport/viewport.hpp`

```cpp
struct InteropSupport { bool exportMemory; bool exportSemaphores; std::string reason; };

class Viewport {
    [[nodiscard]] virtual InteropSupport interopSupport() const = 0;
    // Creates `count` (1 or 2) shared RGBA32F frames of `extent` plus the two timelines, and
    // exports one set of fds (kind as requested). Destroys previous frames (after draining).
    [[nodiscard]] virtual std::expected<std::vector<render::SharedFrameHandle>, core::Error>
    createSharedFrames(render::Extent2D extent, std::uint32_t count, bool exportSemaphores, render::HandleKind kind) = 0;
    // A fresh export of the current frames for a new importer (after a renderer switch).
    [[nodiscard]] virtual std::expected<std::vector<render::SharedFrameHandle>, core::Error>
    exportSharedFrames(render::HandleKind kind) = 0;
    virtual void destroySharedFrames() = 0;                 // after the renderer detached
    // Draws shared slot `slot` this frame: with gpuSync the present submit waits
    // renderDone >= frameNumber and signals readDone = frameNumber; without it the frame is
    // assumed complete (the renderer waited) and readDone is signalled from the CPU side.
    [[nodiscard]] virtual std::expected<void, core::Error>
    presentSharedFrame(std::uint32_t slot, std::uint64_t frameNumber, bool gpuSync) = 0;
    // CPU wait until every submit that read a shared frame has completed (level 1 only).
    virtual void waitForFrameReads() = 0;
    // CPU wait with timeout for renderDone >= frameNumber; false on timeout.
    [[nodiscard]] virtual bool waitRenderDone(std::uint64_t frameNumber, std::chrono::milliseconds timeout) = 0;
    // Copies shared slot `slot` to the CPU (self-check, frame dump); waits for the GPU.
    [[nodiscard]] virtual std::expected<std::vector<glm::vec4>, core::Error> readbackSharedFrame(std::uint32_t slot) = 0;
};
```

`uploadFrame` / `drawFrame` stay for the CPU path; `drawFrame()` draws whichever frame was last
uploaded or presented.

## Invariants

- Fds handed out by `createSharedFrames` / `exportSharedFrames` are owned by the importer and
  closed by it (after a successful import or on failure).
- `detachSharedFrame()` before `destroySharedFrames()`; `createSharedFrames()` after a drain.
- Frame numbers increase by one per rendered frame within a shared-frame generation; a new
  generation resets them (new semaphores).
- With `pipelined`, the application never calls `readbackSharedFrame` on the slot being written.
