# Contract: `tests/compare_frames.py`

Python 3 (standard library only). Compares two binary PPM (P6, 8-bit) frame dumps written by
`RTX_VIEWER_DUMP_FRAME`.

## Usage

```text
compare_frames.py A.ppm B.ppm [--tolerance N] [--max-diff N] [--min-fraction F]
compare_frames.py --self-test
```

| Option | Default | Meaning |
|--------|---------|---------|
| `--tolerance` | 2 | per-channel 8-bit difference counted as "within tolerance" |
| `--max-diff` | 8 | largest allowed per-channel difference anywhere |
| `--min-fraction` | 0.999 | minimum fraction of pixels within tolerance |

Defaults equal FR-002 / SC-001.

## Output (stdout, one line each)

```text
size: 1597x1149
within_tolerance: 0.99987
max_channel_diff: 3
outliers: 241
result: PASS
```

## Exit codes

- `0` — PASS (fraction ≥ `--min-fraction` and max diff ≤ `--max-diff`), or self-test passed.
- `1` — FAIL on the thresholds.
- `2` — usage error, unreadable file, non-P6 input, or size mismatch (message on stderr).

## Self-test

`--self-test` builds two 64x64 images in memory: identical except for a 3-pixel region at +5 and
one pixel at +20. Expects FAIL with defaults (max diff 20 > 8), PASS with `--max-diff 20`
(fraction 1 - 4/4096 ≥ 0.999), and a size-mismatch error for a 32x32 image. Registered in CTest
as `compare_frames_selftest` when `python3` is found; skipped (not failed) otherwise.
