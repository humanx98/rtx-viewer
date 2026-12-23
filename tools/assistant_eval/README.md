# Checking the language model of the Assistant

`phrases.json` has Ukrainian sentences with the scene they are said in and every acceptable end. The score is
about the scene that results, not about the words of the answer.

| Set | Use |
|-----|-----|
| `dev` (12) | to work on the instructions |
| `test` (50) | the model comparison; written before any model was run |
| `holdout` (42) | written after the comparison and before the instructions were changed; checks the change |
| `final` (45) | not used to change the instructions of feature 011; feature 013 did use `test`, `holdout` and `final` to repair what its new operations broke |
| `viewer_dev` (24) | camera, settings, hiding, clearing, snapshots: to work on the instructions |
| `viewer_test` (50) | the same; its one wrong clear led to the check of the words (`canMeanClear`) |
| `viewer_final` (45) | the same; never used to change anything |
| `conversations` (12) | several turns; only information for a later mode with history |

| Verdict | Meaning |
|---------|---------|
| `ok` | an acceptable end |
| `refused` | nothing changed although something was asked for: honest, but no help |
| `wrong` | something else was done |
| `wrong_delete` | something was deleted that nobody asked for |
| `wrong_query` | another question was answered; nothing changed |

`evaluate.py` starts `llama-server` with one model and scores it with a small imitation of the scene
(`scene_sim.py`). It measures load time, time for each sentence and memory (Windows only):

```bash
python -I tools/assistant_eval/evaluate.py --server models/llama.cpp/b13368/llama-server.exe --model models/llm/<file>.gguf --device Vulkan1 --set test,holdout,final
```

`--device` is a name from `llama-server --list-devices`, or `cpu`. `--modes` compares answers by schema with tool calls.

`run_viewer.py` sends the same phrases through the chat of the real viewer and scores the commands it shows:

```bash
python -I tools/assistant_eval/run_viewer.py --viewer build/release/src/rtx-viewer.exe --set test,holdout,final
```

It saves the snapshots of the phrases in `snapshots/`; delete them afterwards.

`results/` has the results that the documents of features 011 and 013 (`viewer-control-*`) refer to. A few dozen sentences written by one
author show large differences between models, not small ones, and not how other people speak.
