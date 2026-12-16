# SPDX-License-Identifier: GPL-3.0-or-later
"""Regression tests for the offline report's integrity and HTML output."""

import hashlib
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "gui"))
from report import render_html, verify_chain


class ReportTests(unittest.TestCase):
    def setUp(self):
        previous = "0" * 64
        self.events = []
        for seq, detail in enumerate(("opened", "sealed"), start=1):
            event = {
                "seq": seq,
                "prev_hash": previous,
                "ts": "2026-12-16T12:00:00Z",
                "actor": "Examiner",
                "event": "NOTE",
                "subject": "EV-1",
                "detail": detail,
            }
            payload = "|".join(
                event[key]
                for key in ("prev_hash", "ts", "actor", "event", "subject", "detail")
            )
            event["hash"] = hashlib.sha256(payload.encode("utf-8")).hexdigest()
            previous = event["hash"]
            self.events.append(event)

    def test_valid_chain(self):
        result = verify_chain(self.events)
        self.assertTrue(result["valid"])
        self.assertEqual(result["entries"], 2)
        self.assertEqual(result["tail"], self.events[-1]["hash"])

    def test_changed_detail_breaks_chain(self):
        self.events[0]["detail"] = "altered"
        result = verify_chain(self.events)
        self.assertFalse(result["valid"])
        self.assertEqual(result["broken_seq"], 1)

    def test_missing_link_breaks_chain(self):
        result = verify_chain(self.events[1:])
        self.assertFalse(result["valid"])
        self.assertEqual(result["broken_seq"], 2)

    def test_report_escapes_user_supplied_text(self):
        data = {
            "generated_at": "2026-12-16T12:00:00Z",
            "case": {
                "case_id": "CASE-1",
                "examiner": "<script>alert(1)</script>",
                "root": "/cases/CASE-1",
            },
            "evidence": [],
            "custody": self.events,
            "checkpoints": [],
            "chain": verify_chain(self.events),
            "summary": {"evidence_count": 0, "verified": 0, "mismatched": 0},
        }
        output = render_html(data)
        self.assertIn("&lt;script&gt;alert(1)&lt;/script&gt;", output)
        self.assertNotIn("<script>", output)
        self.assertIn("Custody chain: VALID", output)


if __name__ == "__main__":
    unittest.main()
