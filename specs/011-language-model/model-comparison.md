# Model Comparison

**Date**: 2026-12-23 | **Machine**: Windows 11, AMD Radeon RX 6800M (12 GB), integrated AMD GPU |
**Program**: llama.cpp b13368 (Vulkan), context 4096, thinking off, temperature 0

**Decision**: Gemma 4 E4B with answers by JSON schema. It is the smallest of the five that never deleted
something nobody asked for. The model twice its size in video memory is not better and takes twice as long.

## Result

50 sentences (`test`), written before any run, with the same instructions for every model. RX 6800M.

| Model | Answer | Right | Refused | Wrong | Wrong delete | Load | Median / longest | Video memory |
|-------|--------|-------|---------|-------|--------------|------|------------------|--------------|
| Qwen3.5-2B Q4_K_M | schema | 24 | 4 | 19 | 3 | 3.0 s | 0.29 / 0.68 s | 1.4 GB |
| | tools | 13 | 5 | 28 | 4 | | 0.39 / 1.71 s | |
| Qwen3.5-4B Q4_K_M | schema | 39 | 3 | 6 | 2 | 3.4 s | 0.56 / 1.18 s | 3.0 GB |
| | tools | 41 | 1 | 8 | 0 | | 1.03 / 2.69 s | |
| Gemma 4 E2B QAT Q4_0 | schema | 34 | 2 | 11 | 3 | 6.8 s | 0.60 / 2.21 s | 1.7 GB |
| | tools | 33 | 2 | 14 | 1 | | 0.51 / 2.40 s | |
| **Gemma 4 E4B QAT Q4_0** | **schema** | **45** | 1 | 4 | **0** | 4.2 s | 0.87 / 10.0 s | 3.1 GB |
| | tools | 43 | 1 | 6 | 0 | | 0.73 / 5.2 s | |
| Gemma 4 12B QAT Q4_0 | schema | 45 | 0 | 5 | 0 | 6.5 s | 1.67 / 3.51 s | 7.6 GB |
| | tools | 42 | 1 | 7 | 0 | | 1.57 / 4.34 s | |

- One of the 45 of E4B is luck: the model thought until its answer was cut off, and doing nothing was right. This
  was also the 10 s. With `--reasoning-budget 0`: 45 right, 0 refused, 5 wrong, 0.77 / 1.74 s.
- The tools run of E4B, and the first of its schema runs, shared the computer with a build. The schema run was
  repeated without it: same answers, same times. The tools times were not repeated.
- E4B needs less video memory than its file is large; about 3.7 GB of RAM are reserved as well.

## Without the graphics card

7 of the 50 sentences, enough for times but not for a score. "First" reads the instructions once after loading.

| Model | CPU: first, median, longest | Integrated GPU: first, median, longest |
|-------|-----------------------------|----------------------------------------|
| Qwen3.5-2B | 6.4, 1.1, 4.3 s | 10.3, 1.5, 4.6 s |
| Qwen3.5-4B | 17.7, 3.0, 9.7 s | 20.9, 4.0, 9.4 s |
| Gemma 4 E2B | 13.5, 1.5, 4.9 s | 26.4, 2.5, 5.8 s |
| Gemma 4 E4B | 20.4, 5.5, 13.1 s | 24.9, 6.3, 12.2 s |

The CPU is a usable emergency solution, and the integrated GPU is no faster than it.

## Better instructions

The instructions were changed only for the chosen model. `holdout` was written before the first change, and
`final` was run once at the end: a set no longer counts once its failures are known.

| Instructions | `test` (50) | `holdout` (42) | `final` (45) |
|--------------|-------------|----------------|--------------|
| 1, of the comparison | 45 | 32, 1 wrong delete | |
| 2, more examples | 47 | 33, 1 wrong delete | |
| 3, the viewer decides which instance is meant | 47 | 35 | |
| 4, a new instance is named by its model | 49 | 39 | **40**, run once |

**40 of 45 (89 %) is the number to expect**; the others are too good, because the instructions were changed after
looking at those sentences. Wrong in `final`: the direction "from me", "wheels up", "a little smaller" (made it
bigger), an unloaded teapot that was added in order to be lifted; refused: "put Lucy to the left" when Lucy is
not loaded.

## What the numbers do not show

- The sentences are few and by one author, who also wrote the instructions. Differences of two or three sentences mean nothing.
- Dictated sentences are imitated, not recorded.
- Scenes have up to four meshes with everyday names.
- One quantisation of each model, one version of llama.cpp, one machine.
- Conversations (12, only E4B): 10 right by schema, 8 by tools. An indication for Smart mode, not more.

## Files

All models are Apache-2.0 and from huggingface.co, fixed to a revision. 19.5 GB together.

| File | Repository @ revision | Bytes | SHA-256 |
|------|-----------------------|-------|---------|
| `Qwen3.5-2B-Q4_K_M.gguf` | unsloth/Qwen3.5-2B-GGUF @ f6d5376b | 1 280 835 840 | `aaf42c8b7c3cab2bf3d69c355048d4a0ee9973d48f16c731c0520ee914699223` |
| `Qwen3.5-4B-Q4_K_M.gguf` | unsloth/Qwen3.5-4B-GGUF @ e87f1764 | 2 740 937 888 | `00fe7986ff5f6b463e62455821146049db6f9313603938a70800d1fb69ef11a4` |
| `gemma-4-E2B_q4_0-it.gguf` | google/gemma-4-E2B-it-qat-q4_0-gguf @ 675cff42 | 3 349 516 256 | `fa401b55b07ee70a54c6dae3903c783a6e65064312529ea57175cb5f8dec6634` |
| `gemma-4-E4B_q4_0-it.gguf` | google/gemma-4-E4B-it-qat-q4_0-gguf @ 4b4a2c1d | 5 154 941 280 | `676c35070db6dbe52f93e9c864ee0fba4eddea94b9c875d9cb10daff453fbaee` |
| `gemma-4-12b-it-qat-q4_0.gguf` | google/gemma-4-12B-it-qat-q4_0-gguf @ 29d09777 | 6 975 879 296 | `93567e57a8fe10b23569b9d9ec38cd005deedf71e29477c421a4b83f418a538b` |

llama.cpp b13368 (MIT), github.com/ggml-org/llama.cpp: Windows zip 30 696 248 bytes, `77549767d85ad0fa04d8c5823394baad7b24ee032e2f444b065c65d51e125a07`;
Linux archive 29 003 767 bytes, `cf3808175fe69d93f2b5283a9585638603cb61a7b4e6bb7e03fc2f8994ebddd5`.

Raw results: `tools/assistant_eval/results/`.
