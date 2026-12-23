# Research: Assistant Panel with Voice Input

*Measured* = checked on the development machine on 2026-12-23: Windows 11, Ryzen 9 5900HX, Radeon
RX 6800M + integrated Radeon, driver 26.10.1, Vulkan SDK 1.4.370, MSVC 14.51.

## R1. whisper.cpp: version and how it is built

- **Decision**: submodule at tag `v1.9.6`, built by its own CMake as **shared libraries** with the
  Vulkan and CPU backends, placed next to the executable. OpenMP, tests and examples are off.
- **Rationale**: ggml compiles the Vulkan-Hpp headers with other settings than this project
  (exceptions on, its own default dispatcher). In one binary the inline functions of the two
  configurations would be merged by the linker, which breaks one of them without a message. Separate
  shared libraries keep them apart; on Linux `ggml-vulkan` hides its symbols. *Measured*: it builds
  with MSVC in about 85 s from nothing; the libraries take 45 MB.
- ggml without OpenMP uses its own threads, so no OpenMP runtime is needed.
- In debug builds the libraries are still optimised: unoptimised matrix code on the CPU is too slow to use.
- `find_package(SPIRV-Headers)` is required by ggml. The LunarG SDK contains it on both platforms;
  with distribution packages on Linux it is `spirv-headers`.

- *Measured*: the CPU detection of ggml reported AVX-512 on a CPU without it, and the first run ended
  with an illegal instruction. The instruction set is therefore fixed to x64 with AVX2.

## R2. Second Vulkan instance

- **Decision**: accept the instance that ggml creates; create it on the first use of voice input.
- **Rationale**: ggml has no way to receive an instance or a device. It creates its instance when its
  device registry is first read, so the project must not list devices through ggml at startup. The
  device list in the panel comes from the project's own instance instead.

## R3. Choosing the device

- **Decision**: the panel lists the discrete and integrated GPUs of the project's instance and `CPU`.
  At load time the choice is matched to a ggml device by name and by its position among devices with
  the same name. Default: first discrete GPU, then first integrated GPU, then CPU.
- **Rationale**: *measured*: ggml's device 0 is the integrated GPU here, so its default would be the
  slow one. ggml reports `VkPhysicalDeviceProperties::deviceName`, the same string the viewer shows;
  no stronger identity is available on both platforms (the AMD driver on Windows has no PCI address).
- When the GPU is not offered by ggml or loading fails (for example too little memory), the model is
  loaded on the CPU and the panel shows the reason.

## R4. Models

- **Decision**: default `large-v3-turbo-q5_0` (574 MB). Offered too: `large-v3-turbo-q8_0` (874 MB),
  `large-v3-q5_0` (1081 MB), `medium-q5_0` (539 MB), `small-q5_1` (190 MB). Any other `ggml-*.bin` in
  the folder is listed as well. Source: `huggingface.co/ggerganov/whisper.cpp`, pinned to one commit.
- **Rationale**: turbo has the encoder of large-v3, which carries the quality for Ukrainian, with a
  much faster decoder. The others allow the comparison that the owner asked for: slower and better,
  or smaller and weaker. The pinned commit fixes the content, so the exact size can be checked.
- The folder is `models/` in the repository root, ignored by git: one copy for all builds, and it
  survives deleting the build directory.

## R5. Download

- **Decision**: run the system's `curl` as a child process, writing to `<name>.part`; rename after the
  size was checked. Progress is the size of the file. Cancel ends the process and keeps the part file;
  the next download continues it.
- **Rationale**: approved by the owner. Windows 11 contains `System32\curl.exe`; it is started by its
  full path, so no other `curl` in `PATH` can take its place. On Linux `curl` is looked up in `PATH`;
  without it the panel says so and names the folder for a manual download. HTTPS only, also after
  redirects; the user's `.curlrc` is ignored.
- **Alternatives considered**: WinHTTP + libcurl (two implementations and a build dependency on
  Linux); a TLS library as a submodule (large, and its updates would be our duty).

## R6. Recognition settings

- **Decision**: beam search with 5 beams, no timestamps in the text, temperature fallback as in the
  library, one state per model, threads = number of physical cores (half of the logical ones).
- The vocabulary goes into `initial_prompt` with `carry_initial_prompt`, so that phrases longer than
  the 30 s window keep the hint. Limit: half of the text context minus one, 223 tokens. Beyond it the
  library silently drops the **first** terms, so the token count is checked and shown in the panel.
- The prompt is a hint, not a rule: it makes a spelling more likely.
- Whisper invents text for silence and noise, so such recordings are not passed on (FR-009).
  *Measured*: an almost silent recording of the microphone became the credits of a subtitle author,
  and noise became "Дякую.". The no-speech probability of the library is 0.000 for noise and speech
  alike with this model, so the project compares the loudness of 0.1 s windows with the background.
- An exception of ggml-vulkan (device memory) can pass through the C interface of whisper. The one
  source file that calls it is compiled so that such an exception can be caught (`/EHs` on MSVC). A lost device
  ends the process inside ggml; this cannot be prevented from outside.

- *Measured*: stopping is possible only between the steps of the library. On the CPU the encoder is
  one step of several seconds, so the viewer hides its window at once when it is closed and the
  process ends up to about 10 s later. On the RX 6800M it takes about half a second.

## R7. Microphone

- **Decision**: miniaudio 0.11.26 as a static library; capture at 16 kHz, mono, 32-bit float, which is
  what Whisper expects; miniaudio converts. A separate thread opens, starts and stops the device.
- **Rationale**: opening a device takes noticeable time, longer for Bluetooth headsets, and must not
  block the window. The device is opened when the button is pressed and closed when it is released, so
  nothing listens in between. The panel shows `Starting microphone` until the first samples
  arrive, because words spoken before that are lost.
- On Linux miniaudio loads PulseAudio or ALSA at run time; no new development package is needed.

## R8. Text input and push-to-talk in Dear ImGui

- Holding: `IsItemActive()` of a button that is excluded from keyboard navigation; otherwise `Space`
  on the focused button would record.
- Focus loss: ImGui releases all mouse buttons when the window loses focus, so the button is no
  longer active and recording ends. While minimised the viewer draws no frames, so the application
  ends the recording itself.
- While the input field is active ImGui works on its own copy of the text. A transcript is therefore
  added inside the field's callback when it is active, and to the string directly when it is not.
- After the button is released the input field gets the keyboard focus, so `Enter` sends the text.
- `WantTextInput` already blocks WASD and `Ctrl` shortcuts while a field is active.

## R9. Font

- **Decision**: `Roboto-Medium.ttf` from the Dear ImGui submodule (Apache License 2.0), 16 px.
- **Rationale**: *measured*: it has the Ukrainian alphabet, `’`, `ʼ`, `« »`, `„ “`, `–`, `—`, `…`, `№`;
  only `₴` is missing. No new file has to be added. Dear ImGui loads glyphs on demand, so no ranges
  have to be listed. If the file cannot be read, the default font stays and a warning is logged.

## R10. No Russian in the recognised text

- *Measured*: with the language set to Ukrainian the model still wrote a Russian letter now and then,
  for example `выберетеся` instead of `виберетеся`. The language is only a hint to the model.
- **Decision**: a logits filter forbids every token with `ё ъ ы э` before the model chooses, also when
  the two bytes of a letter are split over two tokens. The model then takes its next best spelling.
  Automatic detection compares only the probabilities of Ukrainian and English.
- **Alternatives**: replacing letters in the finished text (`ы` → `и`) would keep Russian spellings;
  `suppress_regex` of the library checks the whole vocabulary at every step and does not see split letters.
- **Limit**: a Russian word written only with letters that both alphabets have is not recognised as Russian.
