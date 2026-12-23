# Contract: Renderer Interface, Scene Functions

`addObject` of feature 001 is replaced by:

```cpp
virtual std::expected<void, core::Error> addMesh(scene::MeshId id,
                                                 std::shared_ptr<const scene::Mesh> mesh) = 0;
virtual std::expected<void, core::Error> removeMesh(scene::MeshId id) = 0;
virtual std::expected<void, core::Error>
addInstances(std::span<const InstanceInput> instances) = 0;  // id, mesh, placement
virtual std::expected<void, core::Error> removeInstance(scene::InstanceId id) = 0;
virtual std::expected<void, core::Error> setPlacement(scene::InstanceId id,
                                                      const glm::mat4& placement) = 0;
```

- All wait for the renderer's outstanding frame first and invalidate the previous `FrameView`.
- `addMesh` uploads the geometry and builds the bottom-level structure once. The picture does not change.
- `addInstances` adds all or none, with one top-level build. It MUST NOT upload or build geometry. Every
  instance refers to a mesh that was added before.
- `removeInstance` leaves the mesh in place. Without instances the renderer shows the background.
- `removeMesh` removes the mesh and its instances with at most one top-level build and frees the geometry.
- `setPlacement` builds only the top-level structure, in place. It MUST NOT upload or build geometry.
- An unknown id is an error and changes nothing. An id that was removed may be added again. Ids do not have to
  grow; the order in the top level is the order of the instance ids.
- When a build fails, meshes and instances are as before the call.
- None of this time is part of `RenderResult::gpuTimeMs`.
