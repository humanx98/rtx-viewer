# Contract: Panel, Files and Environment

## Panel

| Element | Behaviour |
|---------|-----------|
| History | under a sentence: each operation as a text command, followed by its result; then what was not tried |
| Status line | waiting, loading, thinking with seconds and `Stop`; a line when the model runs on the CPU instead of the GPU |
| Input field | a sentence that cannot be taken now stays in it; the notice says why |
| Download | shown while the program or the chosen model is missing: names, sources, size; progress and `Cancel` |
| `Language model settings` | model, device, whether it is in memory, `Free the memory` |

## Files (all ignored by git)

| Path | Content |
|------|---------|
| `models/llm/*.gguf` | language models |
| `models/llama.cpp/<build>/` | the unpacked release of llama.cpp |

## Environment variables (scripted checks)

| Variable | Effect |
|----------|--------|
| `RTX_VIEWER_LLM_MODEL` | model at startup: file name without `.gguf` |
| `RTX_VIEWER_LLM_DEVICE` | `cpu` or a part of the GPU name |
| `RTX_VIEWER_LLM_IDLE_SECONDS` | time without use until the process ends |
| `RTX_VIEWER_COMMANDS` | may contain sentences; each waits for everything before it, and the next message for its answer |
