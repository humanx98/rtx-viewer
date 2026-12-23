# Contract: Assistant Panel, Files and Environment

## Panel

| Element | Behaviour |
|---------|-----------|
| History | user messages, newest at the bottom; under a dictated one a dim line per phrase: length, time, device, model |
| Input field | several lines with wrapping; `Enter` sends, `Shift+Enter` starts a new line |
| `Hold to talk` | records while held; disabled with a reason when there is no model |
| `Send` | disabled while the field is empty |
| Status line | microphone, recording time and level, loading, recognising, last phrase, hints and errors |
| `Voice settings` | model, device, language, vocabulary with number of terms and path |
| `Download` | shown when the chosen model is missing: size and source; progress and `Cancel` while running |

## Files

| Path | Content |
|------|---------|
| `config/voice_terms.txt` | vocabulary, in git, edited by the user, read before every phrase |
| `models/ggml-*.bin` | speech models, ignored by git |

## Environment variables (scripted checks)

| Variable | Effect |
|----------|--------|
| `RTX_VIEWER_VOICE_MODEL` | model at startup, by its name without `ggml-` and `.bin` |
| `RTX_VIEWER_VOICE_DEVICE` | `cpu` or a part of the GPU name |
| `RTX_VIEWER_VOICE_LANGUAGE` | `uk`, `en` or `auto` |
| `RTX_VIEWER_VOICE_TERMS` | another vocabulary file |
| `RTX_VIEWER_VOICE_TEST` | audio files separated by `;`, recognised one after the other as if spoken; every result is logged |
| `RTX_VIEWER_VOICE_TEST_EXIT` | `1` closes the window after the last file |
