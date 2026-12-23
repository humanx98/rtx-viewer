# Contract: Renderer Interface, Additions

```cpp
virtual std::expected<void, core::Error> removeObject(scene::ObjectId id) = 0;
virtual std::expected<void, core::Error> setPlacement(scene::ObjectId id,
                                                      const glm::mat4& placement) = 0;
```

- Both wait for the renderer's outstanding frame first and invalidate the previous `FrameView`.
- An unknown id is an error and changes nothing.
- `removeObject` frees the geometry of the object. Removing the last object leaves an empty scene that
  still renders the background.
- `setPlacement` builds only the top-level structure. It MUST NOT upload or build geometry.
- `addObject` accepts an id that was removed before. Ids do not have to grow; the order of the objects
  in the top level is the order of their ids.
- When a build fails, the objects are as before the call.
- None of this time is part of `RenderResult::gpuTimeMs`.
