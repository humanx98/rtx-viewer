# rtx-viewer

A C++23 desktop viewer for Linux and Windows, for comparing the ray tracing
performance of several GPU backends on identical scenes. It loads Wavefront OBJ meshes, shows them in a window that is all picture,
rendered as world-space surface normals, lets you orbit (mouse) and move (WASD) the camera, and
displays the GPU time of the ray dispatch for the active backend. Models are loaded, placed,
repeated, hidden and deleted, the camera is moved and the settings are changed with text commands or with ordinary Ukrainian sentences, which a language model on
your machine or [Claude](#claude) understands. The first backend is the
Vulkan ray tracing pipeline (`VK_KHR_ray_tracing_pipeline`); Vulkan ray query and HIPRT follow.

The project rules live in [`.specify/memory/constitution.md`](.specify/memory/constitution.md);
the first feature is specified in
[`specs/001-vulkan-rt-obj-viewer/`](specs/001-vulkan-rt-obj-viewer/spec.md).

## Prerequisites

On both platforms: CMake 3.28+, Ninja, the LunarG Vulkan SDK (headers, loader, `glslc`), and a
discrete GPU with hardware ray tracing and a driver exposing `VK_KHR_ray_tracing_pipeline`.

**Windows** (11, x64):

- Visual Studio 2026 (MSVC 19.50+) with the workload "Desktop development with C++"; it includes
  CMake and Ninja.
- The installer of the Vulkan SDK sets `VULKAN_SDK`; nothing else has to be set up.
- Optional: LLVM (`clang-format`, `clang-tidy`) for the quality gates, Python 3 for the frame
  comparison script.

Configure and build in an x64 developer prompt of Visual Studio ("x64 Native Tools Command
Prompt", or PowerShell after `Launch-VsDevShell.ps1 -Arch amd64`). The program itself runs from any
prompt.

**Linux** (X11 or Wayland):

- GCC 14+ or Clang 18+.
- The Vulkan SDK set up for your shell: `source <sdk>/<version>/setup-env.sh`.
- System packages (Ubuntu / Debian names); also `spirv-headers` when the Vulkan headers do not come
  from the LunarG SDK:

```bash
sudo apt install pkg-config libgtk-3-dev xorg-dev libwayland-dev libxkbcommon-dev clang-format clang-tidy
```

Configuration fails with a message naming the missing package or tool.

## Build, test, run

```bash
git submodule update --init --recursive
```

```bash
cmake --preset debug
```

```bash
cmake --build --preset debug
```

```bash
ctest --preset debug --output-on-failure
```

```bash
./build/debug/src/rtx-viewer
```

On Windows the program is `build\debug\src\rtx-viewer.exe`; every other command is the same.

Use `--preset release` for an optimized build. The unit tests need no GPU, display, microphone or
speech model.

## Quality gates

```bash
cmake --build --preset debug --target format-check tidy
```

`format` reformats in place. All project targets build with warnings as errors; third-party code
under `third_party/` (git submodules) is exempt.

## Controls

| Action | Effect |
|--------|--------|
| `Chat` / `Controls` | What the panel shows; nothing is lost by switching |
| Minus / `Panel` | Collapse the panel to one button and open it again |
| Controls → Scene | `Open OBJ` (`Ctrl+O`) adds a model, `Undo` takes the last change back, `Clear` deletes all objects |
| Controls → Camera | `Front`, `Side`, `Top`, and `Reset` to the view of the start |
| Controls → Rendering | `Pause` / `Resume`, `Snapshot`, renderer, GPU, viewport GPU, [frame path](#gpu-frame-path), VSync, messages |
| Controls → `Voice and Claude` | Who answers, and the settings of Claude, speech and the local model |
| Left-drag in the picture | Orbit the camera |
| `W` / `A` / `S` / `D` | Move forward / left / back / right, unless you are typing |
| Chat → `Enter` or `Send` | Run the command (`/help`) or send the sentence (`Shift+Enter`: new line) |
| Chat → hold the microphone | Record speech while the button is held; the text is added to the input field |
| `Ctrl+Q` | Quit |

`rtx-viewer [--backend vulkan-rt|vulkan-rq|hiprt] [--gpu <text>] [--viewport-gpu <text>] [model.obj ...]`
loads the given files at startup; `--backend` (or `RTX_VIEWER_BACKEND`) picks the backend active
at startup, `--gpu` (or `RTX_VIEWER_GPU`) the renderer GPU and `--viewport-gpu` (or
`RTX_VIEWER_VIEWPORT_GPU`) the GPU that presents to the window. The GPU options are
case-insensitive substrings of the device name and must match exactly one device; otherwise a
message explains why and the default is used.

The picture fills the window. The panel floats over it at the right, and the camera shows its target in the middle of the part
that stays free, so nothing is framed behind the panel. When less than a quarter of the window is free, the panel is not
taken into account. The label at the top left has the frame rate and the trace time. An error appears in red under it for 15 seconds and
stays under **Messages** in Controls. What is not possible at the moment is dimmed; hold the pointer over it to read why.

**Renderer** picks the backend and **GPU** the device it runs on: discrete GPUs that meet the backend's requirements are
selectable, integrated and incapable devices are listed dimmed with the reason. Choosing a backend or a
device re-creates the renderer with the scene re-added and the camera kept. **Viewport GPU** lists the devices that can present to the
window; choosing one rebuilds the presentation side (device, swapchain, UI backend) while the
scene, camera and renderer stay. The renderer and the viewport may run on different GPUs; frames
then travel through the CPU.

The **VSync** switch limits the frame rate to the refresh rate of the
display (present mode FIFO). It is on by default and can be switched at any time. **Switch it off
when you compare backends**: the frame rate is then unlimited (the first available of IMMEDIATE /
MAILBOX), while with vsync the GPU is idle most of the time, may lower its clocks and then reports
longer trace times.

**Pause** stops rendering while you do not need it, so that the GPU is
almost idle; the button then reads **Resume**. The last frame stays visible, mouse and keys do not move the camera,
and no trace time or frame rate is shown. Everything else keeps working, including the chat: a change of the scene or the camera
through the chat traces one new picture.
A single new frame is rendered when the picture has to change: after resizing the window, opening or collapsing the panel, opening a
model, changing the scene with a command or choosing another backend or GPU. The viewer always starts unpaused.

Environment variables: `RTX_VIEWER_VSYNC=1|0` starts with vsync on or off (default: on);
`RTX_VIEWER_VALIDATION=1|0` forces the Khronos validation layer on or off
(default: on in debug builds); `RTX_VIEWER_PREFER_SRGB=1` (debug builds) prefers an sRGB
swapchain format to check the sRGB compensation; `RTX_VIEWER_DUMP_FRAME=<file.ppm>` writes the
first rendered frame (after the command-line models are loaded) to a PPM file, and
`RTX_VIEWER_EXIT_AFTER_DUMP=1` closes the window afterwards.
`RTX_VIEWER_INTEROP_FAIL=buffer|semaphore|runtime` (debug builds) makes a frame-path self-check
fail or injects a run-time failure on the 100th GPU frame (fallback checks).
`RTX_VIEWER_SWITCH_TEST=<n>` performs n backend switches (cycling through every supported
backend in list order) and
`RTX_VIEWER_VIEWPORT_SWITCH_TEST=<n>` n viewport device changes before the dump;
`RTX_VIEWER_LOG_STATS=1` logs every stats refresh (scripted checks).
`RTX_VIEWER_UI_SCALE=<factor>` (0.5 to 4) replaces the scaling of the display for text and controls, and
`RTX_VIEWER_WINDOW=<width>x<height>` sets the size of the window at the start, in pixels.

## Chat

The panel opens on a text chat with voice input. A message that starts with `/` is a
[scene command](#scene-commands); every other message is a [sentence](#sentences) for the language
model on your machine, or a message to [Claude](#claude).
The history is not saved. Every message has a button that copies it.

An answer that changed something ends with a line such as "3 changes" and `Undo`, which takes back exactly these changes. When
anything else was changed after them, the button is dimmed; `/undo` still goes back step by step. For answers of Claude, the arrow in this line
shows the commands.

Hold the microphone button while you speak and release it when you are done. The recording is recognised
on this machine and its text is added to the input field, where you can correct it before sending;
nothing is sent by itself, unless **Send speech at once** in `Voice and Claude` is on (off at every start; what is in the input field
stays there). Recordings under 0.3 s and recordings without speech are ignored, and a recording ends
after 120 s or when the window loses the focus. Audio is never stored and never leaves the machine.

Voice input needs a speech model in `models/` (not in git). The panel offers to download
`ggml-large-v3-turbo-q5_0.bin` (574 MB, from `huggingface.co/ggerganov/whisper.cpp`) with the `curl`
of the system; Windows includes it, on Linux install the package `curl`. An interrupted download
continues where it stopped. After that no network is needed. Other
[whisper.cpp](https://github.com/ggml-org/whisper.cpp) models work too: put `ggml-<name>.bin` into
`models/` and choose it as the **Speech model** in Controls, `Voice and Claude`. The model is loaded at the first use of the button
and then stays in the memory of the chosen device; choosing another model or device frees it.

The section also has the model, the device (the discrete GPU by default, other GPUs, the CPU) and
the language (Ukrainian by default, English, or detection between these two). Russian is not
supported: recognition cannot write the letters `ё ъ ы э`. When the GPU cannot load the model, the CPU
is used and the panel says so.

Do not compare backends while speech is being recognised on the same GPU: trace times are then up
to two and a half times longer. Closing the viewer during recognition on the CPU hides the window at
once; the process ends a few seconds later.

`config/voice_terms.txt` lists terms that recognition should know, one per line; edit it at any
time, it is read before every phrase. Keep it short: the model reads at most 223 tokens (parts
of words), and the panel warns when the list is longer.

For scripted checks, `RTX_VIEWER_VOICE_TEST=<file>[;<file>…]` recognises audio files (WAV, MP3,
FLAC) as if they were spoken and logs the result; the other variables are listed in the
[contract](specs/008-assistant-panel/contracts/ui.md).

### Sentences

Messages without `/` go to Claude or to a local model; choose under **Who answers** in Controls, `Voice and Claude`. **Claude** is selected at every
start. Nothing is sent before your first message, the viewer never switches by itself, and commands with `/` need neither.

### The local model

Write or dictate in Ukrainian what should happen, for example «Додай чайник і підніми його на 0,5». A
language model turns the sentence into commands for scene, camera and settings, the viewer checks and runs them, and the chat shows
every command with its result. One `/undo` takes back everything one sentence did.

- Every message is understood on its own. Name the object each time: "it" and "a bit more" are known only
  within one sentence.
- «Сховай куб і подивись зверху», «Покажи Люсі повністю», «Підійди камерою вдвічі ближче», «Вимкни vsync», «Перемкнись на
  HIPRT», «Збережи знімок під назвою вежа», «Очисти сцену» work too.
- The scene is only cleared when the sentence has words for it, such as "очисти" or "видали все"; otherwise the viewer
  refuses, whatever the model answers.
- The model knows the names in the scene and in the model list, not positions, sizes or the place of the camera. Right is
  +X, up is +Y, towards you is +Z of the scene.
- What is not a command (colours, light, "on top of the cube", the angle of view) is refused, and then nothing changes,
  also when another part of the sentence would be possible.
- When a command fails, the ones before it stay, the ones after it are not tried, and the answer says so.
- The model can be wrong, in about one of ten new sentences. Look at the shown commands, and use `/undo`.

The model runs in a process of its own, `llama-server` of [llama.cpp](https://github.com/ggml-org/llama.cpp),
which the viewer starts with the first sentence and ends after five minutes without one, and always when the
viewer itself ends. It listens on `127.0.0.1` only and wants a key that is new at every start. Nothing leaves
the machine.

The panel offers to download both parts once, with `curl` and `tar` of the system, checked by SHA-256:
llama.cpp (30 MB, into `models/llama.cpp/`) and the model Gemma 4 E4B (5.2 GB, Apache-2.0, into
`models/llm/`), which takes about 3 GB of video memory while it is loaded. Any other
`*.gguf` file in `models/llm/` can be chosen as the **Local model** in `Voice and Claude`, and so can the device (the discrete
GPU by default, other GPUs, the CPU). When the GPU cannot load the model, the CPU is used and the panel says
so. How the model was chosen, with its results and limits, is in the
[comparison](specs/011-language-model/model-comparison.md).

Do not compare backends while the model is thinking on the same GPU: trace times are then longer.

### Claude

Claude sees positions, sizes and snapshots, does several steps, answers questions and remembers the conversation:

- "Додай ще один куб, постав його праворуч від першого впритул і поверни на 45 градусів", then "Підніми його ще трохи"
- "Зроби куб такої ж висоти, як Люсі", "Яка матриця в Люсі?", "Подивись на сцену і скажи, що ти бачиш"
- "Постав 100 пар: Люсі стоїть на кубі, сіткою 10 на 10, щоб пари не торкалися одна одної, і покажи всю сцену"

For many objects Claude sends one list of up to 1000 changes and questions. The viewer runs all of it between two frames, or, when
one entry fails, none of it. The chat shows the first commands of a long list and how many there were.

Every change is shown as the command that does the same; one `/undo` takes back everything that one message changed.
**Stop** ends the work at once and keeps what was done. A message takes about 2 to 6 seconds; one that writes hundreds of
changes takes about half a minute.

**What you need**: [Claude Code](https://claude.com/claude-code) installed and signed in with your Claude subscription (run
`claude` in a terminal and use `/login`). The viewer runs this program for each message. It never asks for,
sees or stores your login or a key. When the program is missing or not signed in, the answer says what to do; you can also
choose the local model.

**What leaves the computer**: with Claude, your messages, the scene data (names, positions, sizes) and the snapshots are
sent to Anthropic, and Claude Code keeps the conversations in your user folder. With the local model nothing is sent.

**What it costs**: messages count towards the limits of your plan and nothing else. The viewer removes API keys and
other ways of paying from the environment of Claude Code, accepts only a subscription login, and ends Claude Code
when it reports paid usage. **Money could still be charged when you have switched on paid usage beyond the limit
in your Claude account**: the first message beyond the limit may be counted before the viewer sees it. Switch that off
in the settings of your account to be sure.

**What Claude can do**: only use the tools of the viewer. They can save new pictures into `snapshots/` and nothing else on
the disk. It has no other files, no commands, no web, none of your
other MCP servers, and none of your settings, hooks or plugins of Claude Code. The process ends with each
message, with **Stop** and with the viewer, also when the viewer crashes.

`Voice and Claude` has the model (Haiku is the default; Sonnet and Opus use more of your limits), a new
conversation, and another check of the login. Environment variables: `RTX_VIEWER_ASSISTANT=local` (start with the local model),
`RTX_VIEWER_CLAUDE_MODEL=<name>`, `RTX_VIEWER_CLAUDE=<path of the program>`.

### Other Claude Code sessions

A Claude Code session of your own, in a terminal, can also look at the scene and change it, through the MCP server of the
viewer. It is off at every start.

1. Find **Other Claude Code sessions** in Controls, `Voice and Claude`, and switch on **May look at this scene**, for questions and
   snapshots only, or **May change this scene**, which includes looking.
2. Press **Copy the command**, run it once in a terminal, and start a new session with `claude`.
3. Write, for example, "Постав Люсі на куб у вʼювері і зроби знімок".

The viewer has to be open with the switch on. The changes appear in the chat, and each call is one step for `/undo`, also a
list with hundreds of changes. Switching off **May change this scene** leaves looking on; switch off the other one to stop the server. The
server listens on `127.0.0.1` only, and refuses web pages and everybody without the key. The key is in the copied command and in
`.cache/mcp_key`, which git ignores; do not share it. For a new one switch the server off, delete the file, switch it
on, and run `claude mcp remove --scope user rtx-viewer` before the new command. `RTX_VIEWER_MCP=1` switches both on at
the start, `RTX_VIEWER_MCP=read` only looking; `RTX_VIEWER_MCP_PORT` changes the port (47391).

The tools are in the [contract](specs/012-claude-assistant/contracts/mcp-tools.md), and lists, `run_list`, in
[their own](specs/014-operation-lists/contracts/run-list.md).

## Scene commands

Type a command into the chat. No model is behind it: a wrong command changes nothing and
is answered with the correct usage.

| Command | Effect |
|---------|--------|
| `/help [command]` | List the commands, or explain one |
| `/list` | List the meshes, below each its instances |
| `/info <object>` | Of a mesh: file, triangles, bounding box, instances. Of an instance: mesh, position, rotation, scale, matrix, bounding box, size, triangles |
| `/bounds <object>` | Bounding box and size: of an instance in the scene, of a mesh in its own coordinates |
| `/matrix <instance> [16 numbers]` | Show the matrix, or set it row by row (12 numbers leave out `0 0 0 1`) |
| `/position <instance> <x> <y> <z>` | Put the centre of the instance there |
| `/move <instance> <x> <y> <z>` | Move the instance by this distance |
| `/rotation <instance> <x> <y> <z>` | Set the rotation in degrees |
| `/rotate <instance> <x> <y> <z>` | Rotate the instance further |
| `/scale <instance> <factor>` or `<x> <y> <z>` | Set the scale; 1 is the size after loading, a negative value mirrors |
| `/resize <instance> <factor>` or `<x> <y> <z>` | Multiply the present scale |
| `/models` | List the models that can be loaded |
| `/add mesh <model> [name]` | Load a model; it appears as its first instance |
| `/add instance <mesh> [name]` | Show a loaded mesh once more |
| `/rename <object> <name>` | Rename a mesh or an instance |
| `/delete instance <instance>` | Delete one instance; its mesh stays loaded, also without instances |
| `/delete mesh <mesh>` | Delete a mesh with all its instances and free its memory |
| `/clear` | Delete all meshes and instances; camera and settings stay |
| `/hide <instance>`, `/show <instance>` | Take an instance out of the picture without deleting it, and bring it back |
| `/camera` | Position, target, distance and angles |
| `/camera position <x> <y> <z>`, `/camera look <x> <y> <z>` | Put the camera at a point; turn it to a point |
| `/camera orbit <right> [up]` | Move it around its target, in degrees; negative: left, down |
| `/camera closer [factor]`, `/camera farther [factor]` | Divide or multiply the distance; 1.5 times without a number |
| `/camera front`, `back`, `left`, `right`, `top`, `bottom` | Look from this side: front is +Z, right is +X |
| `/camera frame <object>`, `/camera reset` | Show all of an object from the present direction; the view of the start |
| `/settings` | All settings with their possible values, frame rate and trace time |
| `/set <setting> <value>`, `/pause`, `/resume` | Change a setting, see below |
| `/snapshot [name]` | Save the picture as PNG in `snapshots/` |
| `/undo` | Take the last change back: scene, camera or setting (up to 100) |

A **mesh** is a loaded model, for example `lucy`; an **instance** is one appearance of it in the scene, for
example `lucy_1`. All instances of a mesh share its geometry in RAM and in video memory, so another one
costs next to nothing. `<object>` is either.

Meshes and instances are given by name or by an id such as `#3`; the case of the letters A-Z does not
matter. Write names with spaces in double quotes. Y is up. A new instance has its centre at `0 0 0`, and
its largest side is 2 units long; when others are at the same place, the answer names them. Rotations turn
an instance around its centre, around the axes of the scene in the order X, Y, Z.

A model that is loaded already is not loaded again: `/add mesh` points to `/add instance`, and
`Open OBJ` and the command line add an instance.

`/set` has the settings of the Controls, and both always agree: `pause`, `vsync`, `shared-buffer` and `shared-semaphore`
are `on` or `off`, `frames-in-flight` is `1` or `2`, `backend` is `vulkan-rt`, `vulkan-rq` or `hiprt`, and `gpu` and
`viewport-gpu` take a part of the name, or `discrete` or `integrated`. What is not possible is refused with the
reason. The viewport GPU cannot be changed while the window is minimized.

`/undo` takes back the last change, whatever it was. One message is one step, also when it changed scene, camera and
settings. Movements with mouse and keys with nothing else between them are one step, and so is each click in the
Controls, or a model opened with `Open OBJ`. The models of the command line stay. A setting that cannot be brought back is
named and skipped. There is no redo, and the scene is not saved.

A snapshot has the size of the window and shows the scene only, with the target of the camera in its middle. Without a name it gets date and time. An existing file is
never replaced: the new one gets a number. The name cannot contain a folder. `snapshots/` is ignored by git, and `/undo`
does not delete files.

After `/delete mesh` or `/clear`, `/undo` reads the file again and brings back the mesh with all its instances. If the
file is missing or damaged, the answer names it and nothing changes: put it back and repeat `/undo`; until
then, earlier changes cannot be taken back either. If the file has other content by now, the instances come
back with the new content at the same places, and the answer says so. With HIPRT, the HIP runtime may keep
freed video memory for the next model instead of returning it to the system.

Put your own OBJ files into `assets/` (ignored by git) and add them by name: `/add mesh dragon` loads
`assets/dragon.obj`. `RTX_VIEWER_ASSETS=<folder>` names another folder. The samples `cube`,
`cornellpot` and `lucy` are always available.

For scripted checks, `RTX_VIEWER_COMMANDS="<command>;<command>…"` runs commands after the command-line
models are loaded, one per frame, and logs the answers. Sentences are possible too: each waits for
the message before it, and the message after it waits for the answer. `@<seconds> <command>` is sent that long after the one before it, without waiting, and `@<seconds> stop`
presses **Stop** for Claude. `RTX_VIEWER_LLM_MODEL`, `RTX_VIEWER_LLM_DEVICE` and `RTX_VIEWER_LLM_IDLE_SECONDS` are
explained in the [contract](specs/011-language-model/contracts/ui.md). A frame dump and the switch tests wait for them.

## HIPRT backend

The third backend renders through [HIPRT](https://github.com/GPUOpen-LibrariesAndSDKs/HIPRT)
3.2.0 (submodule `third_party/HIPRT`, built from source with its bundled Orochi loader) on AMD
GPUs via HIP (ROCm on Linux, a HIP distribution on Windows). It is behind the CMake option `RTX_ENABLE_HIPRT` (default ON) and needs the
HIP runtime libraries at configure time: set the environment variable `HIP_PATH` or pass the root
once, it is cached afterwards.

```bash
cmake --preset debug -DHIP_PATH=/opt/rocm
```

On Windows the root is the directory that contains `bin\amdhip64_<n>.dll` and
`bin\hiprtc<version>.dll`.

The configure output states `HIPRT backend: enabled (HIP runtime <version> at <root>)` or
`disabled (<reason>)`; without HIP the project still builds and runs with the two Vulkan
backends, and `--backend hiprt` is then an unknown backend. The paths to the HIP libraries and
to the HIPRT sources are fixed at build time, so the binary works from the build tree without
environment variables but is not relocatable.

HIPRT compiles its ray tracing kernels at first use and caches them in
`build/<preset>/src/hiprt_cache` (next to the executable; delete the directory to force a
recompilation). The first run on a machine takes about half a minute while the viewport shows
`Compiling HIPRT kernels…`; later starts load the cache in about a second. HIPRT lists the HIP
devices under GPU; its default device is the physical GPU currently used by Vulkan,
recognised by its adapter LUID on Windows and its PCI address on Linux.

## GPU frame path

By default every rendered frame travels renderer GPU buffer → CPU memory → viewport GPU buffer,
which costs several milliseconds per frame. When the renderer and the viewport run on the same
physical GPU, the viewer instead shares the frame on the GPU, in three layered levels shown
under **Rendering** in the Controls, each with a switch and the reason when it is not available:

1. **Shared frame buffer**: the renderer writes straight into the viewport's frame memory
   (Vulkan → Vulkan directly, HIPRT → Vulkan through HIP's external memory). The memory is shared
   as an opaque file descriptor on Linux and as an opaque Win32 handle on Windows.
2. **Shared semaphore**: timeline semaphores order the renderer's write before the viewport's
   read on the GPU; without it the order is kept by a CPU wait. (ROCm 7.16 cannot import
   semaphores on Linux, so HIPRT runs with the CPU wait there; on Windows it uses the semaphores.)
3. **Frames in flight (2)**: the next frame is traced while the previous one is presented; one
   frame of latency, off by default.

Before a level can be used, a run-time self-check renders a small frame through the shared
path and compares it with the CPU path (with a one-second timeout); a level whose check fails is
shown as unavailable with the reason. A failure at run time drops to the next lower level and is
logged once. The levels are re-checked after every backend or device change. Startup options
(environment variables in parentheses): `--frame-path auto|cpu|gpu` (`RTX_VIEWER_FRAME_PATH`),
`--frame-sync auto|cpu|semaphore` (`RTX_VIEWER_FRAME_SYNC`), `--frames-in-flight 1|2`
(`RTX_VIEWER_FRAMES_IN_FLIGHT`); `gpu`, `semaphore` and `2` require the level and make startup
fail with the reason when it is unavailable. The measured GPU trace time keeps its scope (the ray
dispatch only) on every path; the handover is outside it.

## Comparing backends

Measure trace times with vsync off (the VSync switch or `RTX_VIEWER_VSYNC=0`): a mostly idle
GPU may lower its clocks and report longer times (0.30 ms instead of 0.07 ms for the cube on an
RX 6800M).

Dump one frame per backend from the same model and compare them (tolerance from the feature
spec: 99.9 % of pixels within 2/255, no pixel beyond 8/255):

```bash
RTX_VIEWER_DUMP_FRAME=/tmp/rt.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer --backend vulkan-rt tests/data/cube.obj
```

```bash
RTX_VIEWER_DUMP_FRAME=/tmp/rq.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer --backend vulkan-rq tests/data/cube.obj
```

```bash
RTX_VIEWER_DUMP_FRAME=/tmp/hiprt.ppm RTX_VIEWER_EXIT_AFTER_DUMP=1 ./build/debug/src/rtx-viewer --backend hiprt tests/data/cube.obj
```

```bash
python3 tests/compare_frames.py /tmp/rt.ppm /tmp/rq.ppm
```

The same in PowerShell:

```powershell
$env:RTX_VIEWER_EXIT_AFTER_DUMP = "1"
$env:RTX_VIEWER_DUMP_FRAME = "$env:TEMP\rt.ppm"; .\build\debug\src\rtx-viewer.exe --backend vulkan-rt tests\data\cube.obj
$env:RTX_VIEWER_DUMP_FRAME = "$env:TEMP\rq.ppm"; .\build\debug\src\rtx-viewer.exe --backend vulkan-rq tests\data\cube.obj
python tests\compare_frames.py "$env:TEMP\rt.ppm" "$env:TEMP\rq.ppm"
```
