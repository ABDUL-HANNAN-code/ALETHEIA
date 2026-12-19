#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build the userspace binaries and run the three M6 A/B experiments.
# Extra arguments are passed to graphs/experiment.py, for example:
#   bash graphs/run_experiments.sh --reps 3
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

if ! python3 -c "import matplotlib" >/dev/null 2>&1; then
    echo "matplotlib missing: apt-get install python3-matplotlib" >&2
    exit 2
fi

make bins experiment-bins >/dev/null

OUT="$ROOT/graphs"
rm -f "$OUT/verify_results.csv" "$OUT/chain_results.csv" "$OUT/acquisition_results.csv" \
      "$OUT/verify_time.png" "$OUT/chain_time.png" "$OUT/acquisition_time.png"

python3 graphs/experiment.py --out-dir "$OUT" "$@"

if [ -f "$OUT/protection_experiment.csv" ]; then
    python3 graphs/experiment.py --only-protection --out-dir "$OUT"
fi

ls -l "$OUT"/*.csv "$OUT"/*.png "$OUT"/environment.txt
