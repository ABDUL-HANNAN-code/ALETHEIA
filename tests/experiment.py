#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Measure the A/B algorithms from the specification.

Usage:
    python3 tests/experiment.py [--sizes 1,4,16] [--out results.csv]

The script creates one case, writes synthetic sources of the requested sizes,
runs acquisition with algorithm A and B, then verifies each image and prints a
CSV table. It does not claim any particular result: run it on your own machine
and report the numbers you observe.
"""

from __future__ import annotations

import argparse
import csv
import os
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(ROOT, "build", "aletheia")


def run(args: list[str], **kwargs) -> subprocess.CompletedProcess:
    return subprocess.run(args, capture_output=True, text=True, **kwargs)


def make_source(path: str, size_mb: int) -> None:
    block = (b"ALETHEIA-EXPERIMENT-" * 4096)[: 1024 * 1024]
    with open(path, "wb") as fh:
        for _ in range(size_mb):
            fh.write(block)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--sizes", default="1,4,16", help="comma-separated sizes in MiB")
    ap.add_argument("--out", help="write CSV to this file instead of stdout")
    args = ap.parse_args()
    sizes = [int(x) for x in args.sizes.split(",") if x.strip()]

    if not os.access(BIN, os.X_OK):
        print(f"build the project first: {BIN} missing", file=sys.stderr)
        return 1

    tmp = tempfile.mkdtemp(prefix="aletheia-exp-")
    rows = []
    try:
        case = os.path.join(tmp, "CASE")
        r = run([BIN, "init", case, "--case-id", "EXP", "--examiner", "experiment"])
        if r.returncode != 0:
            print(r.stderr, file=sys.stderr)
            return 1

        for size in sizes:
            src = os.path.join(tmp, f"source-{size}.raw")
            make_source(src, size)
            for algo in ("A", "B"):
                ev_id = f"EV-{size}-{algo}"
                start = time.monotonic()
                r = run([BIN, "acquire", case, src, "--id", ev_id,
                         "--label", f"{size} MiB {algo}", "--algo", algo])
                elapsed = time.monotonic() - start
                if r.returncode != 0:
                    print(r.stderr, file=sys.stderr)
                    return 1
                rows.append({
                    "experiment": "acquisition",
                    "size_mb": size,
                    "algo": algo,
                    "seconds": f"{elapsed:.3f}",
                    "throughput_mb_s": f"{size / elapsed:.1f}",
                })

                start = time.monotonic()
                r = run([BIN, "verify", case, ev_id])
                elapsed = time.monotonic() - start
                if r.returncode != 0:
                    print(r.stderr, file=sys.stderr)
                    return 1
                rows.append({
                    "experiment": "verification",
                    "size_mb": size,
                    "algo": algo,
                    "seconds": f"{elapsed:.3f}",
                    "throughput_mb_s": f"{size / elapsed:.1f}",
                })
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    writer = csv.DictWriter(sys.stdout, fieldnames=rows[0].keys())
    if args.out:
        with open(args.out, "w", newline="", encoding="utf-8") as fh:
            writer = csv.DictWriter(fh, fieldnames=rows[0].keys())
            writer.writeheader()
            writer.writerows(rows)
        print(f"wrote {args.out}")
    else:
        writer.writeheader()
        writer.writerows(rows)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
