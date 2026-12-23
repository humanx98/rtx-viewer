# Tasks: VSync by Default

- [X] T001 Default to vsync; `RTX_VIEWER_VSYNC=0` switches it off (`src/viewport/vulkan/`)
- [X] T002 `Viewport::vsync` / `setVsync` through the existing swapchain recreation
- [X] T003 "VSync" checkbox in the Viewport section (`src/ui/main_window.*`, `src/app/application.cpp`)
- [X] T004 Update `README.md`
- [X] T005 Validate on Windows: [validation.md](validation.md)
- [ ] T006 Validate on Linux (X11 and Wayland)
