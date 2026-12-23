# Quickstart and Validation: Ordinary Sentences in the Assistant

`RTX_VIEWER_COMMANDS="<sentence>;<command>"` runs messages without typing (see [contracts/ui.md](contracts/ui.md)).

| # | Check | Expected |
|---|-------|----------|
| 1 | Build `debug` and `release` | no warnings |
| 2 | `ctest` for both presets, `format-check`, `tidy` | pass |
| 3 | All phrases through the real viewer: `tools/assistant_eval/run_viewer.py` | score, time and memory (SC-001 to SC-003) |
| 4 | Close the window, crash and kill the viewer while the model is loaded | no `llama-server` after 5 s |
| 5 | Kill `llama-server` between sentences and during one; suspend it | error or restart, the viewer keeps working |
| 6 | Damaged model file; missing program | clear message; download offered |
| 7 | Two viewers at the same time | both answer |
| 8 | `RTX_VIEWER_LLM_IDLE_SECONDS=10` | the process ends, the next sentence starts it |
| 9 | Paused renderer | the sentence is carried out, stays paused |
| 10 | Too little video memory | CPU with a message |
| 11 | Frame rate and trace time while the model answers, compared with before | numbers in validation.md |
| 12 | Scene with thousands of instances | answer, no failure |
| 13 | Download button with empty folders | files checked and unpacked, sentence works |

On Linux: checks 1-13 with GCC and Clang.
