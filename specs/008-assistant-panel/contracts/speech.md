# Contract: Speech Interfaces

Headers in `src/speech/*.hpp` contain no type of whisper.cpp, ggml, miniaudio or an operating system.
`tests/isolation_check.cmake` enforces it. All functions are called from the UI thread and return
at once; work is done on threads owned by the implementations, results are polled once per frame.

## `VoiceRecorder` (implementation: `speech/miniaudio`)

- `start()`: opens the default microphone and records. `stop()`: ends and produces one result.
- `status()`: `Idle`, `Starting`, `Recording`; seconds recorded; level 0..1; microphone name.
- `takeResult()`: the clip or an error, once per `start()`. A microphone that disappears ends the
  recording with what was captured.

## `Transcriber` (implementation: `speech/whisper`)

- `prepare(engine)`: loads the model on the device if it is not loaded.
- `transcribe(request)`: queues a clip with engine, language and vocabulary prompt.
- `release()`: frees the model after the queued work.
- `takeEvent()`: `Loaded` (seconds, device in use, reason for a fallback), `Finished` (transcript,
  prompt tokens, limit), `Failed` (error). Every `transcribe` gives exactly one `Finished` or `Failed`.
- The destructor cancels recognition and waits for the thread.

## `ModelDownload`

- `start(model, folder)`, `poll()`, `cancel()`; progress in bytes. States `Idle`, `Running`,
  `Finished`, `Failed` with a message.
- The final file name appears only after the exact size was checked.
