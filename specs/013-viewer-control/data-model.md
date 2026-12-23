# Data Model: The Whole Viewer Through the Chat

## Operations

| Operation | Fields | Result |
|-----------|--------|--------|
| `ClearScene` | - | `SceneCleared`: meshes, instances |
| `SetVisible` | instance, visible | `VisibilitySet`: instance, whether it changed |
| `SaveSnapshot` | name (optional) | `SnapshotSaved`: path, size |
| `DescribeSettings` | - | `SettingsDescription`: settings, frame rate and trace time |
| `ChangeSetting` | setting, value as text | `SettingChanged`: setting, value before and now, whether it changed |
| `DescribeCamera` | - | `CameraDescription` |
| `PlaceCamera`, `LookAt` | point | `CameraMoved` |
| `OrbitCamera` | degrees to the right, degrees up | `CameraMoved` |
| `ChangeDistance` | factor, closer or farther | `CameraMoved` |
| `ViewFrom` | front, back, left, right, top, bottom | `CameraMoved` |
| `FrameObject` | object | `CameraMoved` |
| `ResetCamera` | - | `CameraMoved` |

`CameraMoved` has the camera after it and notes, for example that the pitch was limited.

## Settings

| Setting | Name | Values |
|---------|------|--------|
| `Pause` | `pause` | `on`, `off` |
| `Vsync` | `vsync` | `on`, `off` |
| `Backend` | `backend` | `vulkan-rt`, `vulkan-rq`, `hiprt` |
| `RendererGpu` | `gpu` | names of the GPUs of the backend |
| `ViewportGpu` | `viewport-gpu` | names of the GPUs of the window |
| `SharedBuffer` | `shared-buffer` | `on`, `off` |
| `SharedSemaphore` | `shared-semaphore` | `on`, `off` |
| `FramesInFlight` | `frames-in-flight` | `1`, `2` |

`SettingInfo`: setting, value in effect, choices. `SettingChoice`: value, display name, why it is not possible (empty: it is), and
the `SettingValue` that brings it about. `SettingValue` is what a step of undo holds: paused, VSync, renderer (backend
and GPU), viewport GPU, or the three choices of the frame path.

## History

A step has a description, a group and one of: a change of the scene (as before), or the state before a change
elsewhere (`OrbitCamera` or `SettingValue`).

```text
undo -> newest change -> scene: revert            -> same group? -> next
                      -> camera: set it back
                      -> setting: apply, wait, then drop
                      -> deleted mesh: load, wait, then revert
```

`SceneInstance` has `visible`. `SceneMirror` is told about visible instances only.
