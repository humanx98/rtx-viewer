# Data Model: Assistant Panel with Voice Input

All types are plain project types; nothing here is saved between runs.

| Type | Fields | Rules |
|------|--------|-------|
| `speech::ModelInfo` | file name, label, expected bytes (0 = unknown), installed | known models from a fixed list, then other `ggml-*.bin` files by name; a known model is installed only with its exact size |
| `speech::SpeechDevice` | kind (`Gpu`, `Cpu`), name, occurrence among equal names | discrete GPUs, integrated GPUs, CPU |
| `speech::Language` | `Ukrainian`, `English`, `Auto` | code `uk`, `en`; `Auto` chooses between these two |
| `speech::AudioClip` | samples, 16 kHz mono | `TooShort` below 0.3 s, `Silent` with less than 0.2 s clearly louder than the background, else `Usable` |
| `speech::Vocabulary` | terms, prompt | one term per line, `#` starts a comment, duplicates and empty lines removed |
| `speech::Transcript` | text, audio seconds, recognition seconds, model, device, language | text is trimmed |
| `assistant::Draft` | text, pending transcripts | a transcript is added at the end, with one space if needed |
| `assistant::Message` | text, phrases | text is trimmed and not empty |

## States of voice input

```text
NoModel ──download──▶ Ready ──press──▶ Starting ──first samples──▶ Recording ──release──▶ Ready
                        ▲                  └──────────release──────────▶ (too short: hint)
                        └── after release a phrase is queued; `recognising` counts queued phrases
```

- Model, device and language can be changed only while nothing is recorded or queued.
- A change of model or device frees the loaded model; the next press loads the new one.
- A new phrase may be recorded while earlier ones are queued; results arrive in order.
- If the draft becomes empty, the phrases collected for it are forgotten.
