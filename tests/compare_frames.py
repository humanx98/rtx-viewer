#!/usr/bin/env python3
"""Compare two binary PPM (P6, 8-bit) frame dumps written by RTX_VIEWER_DUMP_FRAME.

Usage:
    compare_frames.py A.ppm B.ppm [--tolerance N] [--max-diff N] [--min-fraction F]
    compare_frames.py --self-test

Prints size, the fraction of pixels whose every channel differs by at most --tolerance, the
maximum per-channel difference, the number of outlier pixels and PASS/FAIL. Exit codes:
0 PASS (or self-test passed), 1 FAIL on the thresholds, 2 usage error / unreadable input /
size mismatch. Standard library only.
"""

from __future__ import annotations

import argparse
import io
import sys


class PpmError(Exception):
    pass


def _read_token(stream: io.BufferedReader) -> bytes:
    """Reads one whitespace-separated header token, skipping '#' comments."""
    token = b""
    while True:
        ch = stream.read(1)
        if not ch:
            raise PpmError("unexpected end of file in header")
        if ch == b"#":
            while ch not in (b"\n", b"\r", b""):
                ch = stream.read(1)
            continue
        if ch.isspace():
            if token:
                return token
            continue
        token += ch


def read_ppm(data: bytes) -> tuple[int, int, bytes]:
    stream = io.BufferedReader(io.BytesIO(data))
    magic = _read_token(stream)
    if magic != b"P6":
        raise PpmError(f"not a binary PPM (P6), magic is {magic!r}")
    width = int(_read_token(stream))
    height = int(_read_token(stream))
    maxval = int(_read_token(stream))
    if maxval != 255:
        raise PpmError(f"unsupported maxval {maxval} (expected 255)")
    pixels = stream.read(width * height * 3)
    if len(pixels) != width * height * 3:
        raise PpmError("truncated pixel data")
    return width, height, pixels


def write_ppm(width: int, height: int, pixels: bytes) -> bytes:
    return b"P6\n%d %d\n255\n" % (width, height) + pixels


def compare(a: bytes, b: bytes, tolerance: int) -> tuple[float, int, int]:
    """Returns (fraction within tolerance, max channel diff, outlier pixel count)."""
    wa, ha, pa = read_ppm(a)
    wb, hb, pb = read_ppm(b)
    if (wa, ha) != (wb, hb):
        raise PpmError(f"size mismatch: {wa}x{ha} vs {wb}x{hb}")
    total = wa * ha
    if total == 0:
        raise PpmError("empty image")
    max_diff = 0
    outliers = 0
    for i in range(0, total * 3, 3):
        d0 = abs(pa[i] - pb[i])
        d1 = abs(pa[i + 1] - pb[i + 1])
        d2 = abs(pa[i + 2] - pb[i + 2])
        d = d0 if d0 >= d1 and d0 >= d2 else (d1 if d1 >= d2 else d2)
        if d > tolerance:
            outliers += 1
        if d > max_diff:
            max_diff = d
    return (total - outliers) / total, max_diff, outliers


def run(a: bytes, b: bytes, tolerance: int, max_diff_limit: int, min_fraction: float) -> int:
    width, height, _ = read_ppm(a)
    fraction, max_diff, outliers = compare(a, b, tolerance)
    passed = fraction >= min_fraction and max_diff <= max_diff_limit
    print(f"size: {width}x{height}")
    print(f"within_tolerance: {fraction:.5f}")
    print(f"max_channel_diff: {max_diff}")
    print(f"outliers: {outliers}")
    print(f"result: {'PASS' if passed else 'FAIL'}")
    return 0 if passed else 1


def self_test() -> int:
    width = height = 64
    base = bytes((x * 3) % 256 for x in range(width * height * 3))
    other = bytearray(base)
    # Three pixels at +5 and one at +20.
    for p in (10, 200, 3000):
        for c in range(3):
            other[p * 3 + c] = min(255, other[p * 3 + c] + 5)
    for c in range(3):
        other[4000 * 3 + c] = min(255, other[4000 * 3 + c] + 20)
    a = write_ppm(width, height, base)
    b = write_ppm(width, height, bytes(other))

    fraction, max_diff, outliers = compare(a, b, tolerance=2)
    assert outliers == 4, outliers
    assert max_diff == 20, max_diff
    assert abs(fraction - (1 - 4 / 4096)) < 1e-9, fraction
    assert not (fraction >= 0.999 and max_diff <= 8), "defaults must FAIL"
    assert fraction >= 0.999 and max_diff <= 20, "--max-diff 20 must PASS"

    small = write_ppm(32, 32, bytes(32 * 32 * 3))
    try:
        compare(a, small, tolerance=2)
    except PpmError as e:
        assert "size mismatch" in str(e), e
    else:
        raise AssertionError("size mismatch not detected")

    try:
        read_ppm(b"P3\n1 1\n255\n0 0 0\n")
    except PpmError:
        pass
    else:
        raise AssertionError("P3 accepted")

    print("self-test: PASS")
    return 0


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("a", nargs="?", help="first PPM file")
    parser.add_argument("b", nargs="?", help="second PPM file")
    parser.add_argument("--tolerance", type=int, default=2, help="per-channel diff counted as equal (default 2)")
    parser.add_argument("--max-diff", type=int, default=8, help="largest allowed per-channel diff (default 8)")
    parser.add_argument("--min-fraction", type=float, default=0.999, help="minimum fraction within tolerance (default 0.999)")
    parser.add_argument("--self-test", action="store_true", help="run the built-in self-test and exit")
    args = parser.parse_args(argv)

    if args.self_test:
        return self_test()
    if args.a is None or args.b is None:
        parser.print_usage(sys.stderr)
        return 2
    try:
        with open(args.a, "rb") as fa, open(args.b, "rb") as fb:
            return run(fa.read(), fb.read(), args.tolerance, args.max_diff, args.min_fraction)
    except (OSError, PpmError, ValueError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
