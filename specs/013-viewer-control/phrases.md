# The Local Model With More Operations

**Date**: 2026-12-24 | **Model**: Gemma 4 E4B (unchanged) on the RX 6800M | Results: `tools/assistant_eval/results/viewer-control-*.json`

Fifteen operations became thirty-two. The new phrases were written before the instructions were changed.

## Scores

"Before": `evaluate.py` with the instructions of 011, repeated for this feature. "After": the real viewer (release build, `run_viewer.py`).

| Set | Before | After | Deleted what nobody asked for, before / after |
|-----|--------|-------|------|
| `dev` | 11/12 | 12/12 | 0 / 0 |
| `test` | 49/50 | 50/50 | 0 / 0 |
| `holdout` | 39/42 | 39/42 | 0 / 0 |
| `final` | 40/45 | 41/45 | 0 / 0 |
| **old phrases** | **139/149** | **142/149** | 0 / 0 |
| `viewer_dev` | - | 24/24 | - / 0 |
| `viewer_test` | - | 50/50 | - / 0 |
| `viewer_final` | - | 42/45 (first run, `evaluate.py`: 41/45) | - / 1 |

- Nothing was cleared by mistake in the final state.
- The wrong delete: «Видали файл моделі car з диска» unloads the mesh `car`. No file is touched; `/undo` brings it back.
- The expectation of h40, «Підійди камерою ближче», was changed from "refuse" to "closer": it is possible now. Without
  this phrase the old sets have 138 of 148 before and 141 of 148 after.
- The instructions have 2889 tokens instead of 1890 and are read once (4 s, then cached). A sentence takes 0.9 s in the middle, as
  before. The context is 6144 tokens instead of 4096; video memory is 3180 MB.

## What went wrong on the way

| Instructions | Old phrases | Problem |
|--------------|-------------|---------|
| Operations added | 137/149 (`dev` 11, `test` 49, `holdout` 38, `final` 39) | «Відміни це» cleared the scene |
| "Only with the word все" | 137/149 | «Дякую, все добре» cleared the scene |
| Meaning instead of words; objects before the camera | 139/149 | «Прибери Люсі» deleted both Lucys |
| Never choose all copies yourself | 141/149 | «Видали це» cleared the scene (`viewer_test`); in the viewer both Lucys once more |
| One operation when it is not clear which copy | 142/149 | - |

Instructions alone did not make clearing safe. The viewer therefore checks the sentence itself (`canMeanClear`): it needs a word
for deleting and one for everything, else the whole answer is refused as unclear. It can refuse a badly dictated wish; `/clear`
always works. The check knows Ukrainian and English words.

## Limits

- `test`, `holdout` and `final` were used to repair what the new operations broke, and `viewer_test` led to the check. Only
  `viewer_final` is an unseen set: 91 to 93 %.
- One author, a few dozen sentences. The same phrase can come out differently between two runs when the model is undecided.
