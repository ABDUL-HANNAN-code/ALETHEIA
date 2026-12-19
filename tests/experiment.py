#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compatibility entry point for the M6 experiments.

The real harness lives in graphs/experiment.py and also produces the CSVs and
PNG charts committed under graphs/. This wrapper exists because older notes
referenced tests/experiment.py.

    python3 tests/experiment.py [--reps N] [--out-dir graphs]
"""

from __future__ import annotations

import runpy
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.argv[0] = str(ROOT / "graphs" / "experiment.py")
runpy.run_path(sys.argv[0], run_name="__main__")
