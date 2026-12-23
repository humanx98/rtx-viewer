# Implementation Plan: Ordinary Sentences in the Assistant (Simple Mode)

**Spec**: [spec.md](spec.md) | **Research**: [research.md](research.md) | **Date**: 2026-12-23

## Summary

A sentence goes to a language model in a separate `llama-server` process, which answers with a list of
operations in JSON. The viewer checks the list and runs it as one batch in the operations layer of feature
010. No new library: the process, HTTP on 127.0.0.1, JSON and SHA-256 are small parts of `rtx_core`.

## Structure

```text
prompts/simple_mode.txt            instructions for the model (embedded at build time)
prompts/simple_mode_schema.json    schema of the answer (embedded, shared with the comparison script)
src/core/child_process*            + output to a file, + ends with the viewer (job object / PDEATHSIG)
src/core/local_socket*, local_http.*, json.*, sha256.*
src/core/file_download.*, compute_device.*   moved here from src/speech, now used twice
src/language/language_file.*       known models, the server archive, folders
src/language/language_setup.*      selected model and device, download and unpacking
src/language/language_model.hpp    interface: ask, cancel, release, events
src/language/llama_server/         the implementation: protocol (text only) and process
src/assistant/simple_mode.*        scene -> text for the model; answer -> operations
src/assistant/sentence_chat.*      state of one sentence; connects model, operations and chat
src/assistant/commands.*           + operation -> text command, for the answer
src/operations/, src/scene/scene_editor.*    + batches, references, undo groups
tools/assistant_eval/              phrases, comparison script, results
```

```text
sentence -> SentenceChat -> LanguageModel (worker thread) -> llama-server (process, GPU)
                |                                                 |
                |<---------------- JSON with operations ----------'
                '-> parse and check -> SceneOperations::submitBatch -> steps -> Reply
```

## Constitution Check

| Principle | Result |
|-----------|--------|
| I (toolchain, errors) | PASS. Every failure is a `std::expected` error or an event and is shown in the chat. |
| II (isolation) | PASS. The renderer is untouched. Nothing of llama.cpp is linked or included. |
| III (decoupling) | PASS. No change to viewport or frame contracts. |
| IV (performance) | PASS. The model works in another process; its effect on the frame rate is measured in [validation.md](validation.md). |
| V (scene model) | PASS. The scene changes only through the operations of feature 010. |
| VII (dependencies) | PASS with amendment 2.4.0 (`llama-server` as a downloaded program, models outside git). |
| VIII (unit tests) | PASS. Everything except the process with a real model is tested without one. |
| IX (assistant) | PASS with amendment 2.4.0 (model process, local only, viewer checks every operation). |
| Platforms | PASS. `child_process` and `local_socket` have one file for each platform. Linux is not tested on this machine. |

No deviations.
