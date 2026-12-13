#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""ALETHEIA report generator: offline HTML and JSON case reports."""

from __future__ import annotations

import argparse
import hashlib
import html
import json
import os
import sqlite3
import sys
from datetime import datetime, timezone


def _connect(case_dir: str) -> sqlite3.Connection:
    db = os.path.join(case_dir, "case.db")
    if not os.path.isfile(db):
        raise SystemExit(f"not a case directory (missing case.db): {case_dir}")
    conn = sqlite3.connect(f"file:{db}?mode=ro", uri=True)
    conn.row_factory = sqlite3.Row
    return conn


def _rows(conn: sqlite3.Connection, sql: str, args=()) -> list[dict]:
    return [dict(r) for r in conn.execute(sql, args).fetchall()]


def verify_chain(events: list[dict]) -> dict:
    prev = "0" * 64
    for ev in events:
        payload = "|".join(
            str(ev.get(k, "") or "")
            for k in ("prev_hash", "ts", "actor", "event", "subject", "detail")
        )
        expected = hashlib.sha256(payload.encode("utf-8")).hexdigest()
        if ev.get("prev_hash", "") != prev or ev.get("hash", "") != expected:
            return {
                "valid": False,
                "entries": len(events),
                "broken_seq": ev.get("seq"),
                "expected": expected,
                "found": ev.get("hash", ""),
            }
        prev = ev["hash"]
    return {"valid": True, "entries": len(events), "tail": prev}


def build_report(case_dir: str) -> dict:
    case_dir = os.path.realpath(case_dir)
    conn = _connect(case_dir)
    try:
        cases = _rows(conn, "SELECT * FROM cases")
        if not cases:
            raise SystemExit("case database is empty")
        case = cases[0]
        case_id = case["case_id"]
        evidence = _rows(
            conn,
            "SELECT * FROM evidence WHERE case_id=? ORDER BY id",
            (case_id,),
        )
        custody = _rows(
            conn,
            "SELECT * FROM custody WHERE case_id=? ORDER BY seq",
            (case_id,),
        )
        checkpoints = _rows(
            conn,
            "SELECT * FROM checkpoints WHERE case_id=? ORDER BY id",
            (case_id,),
        )
        protection = _rows(conn, "SELECT * FROM protection ORDER BY device")
    finally:
        conn.close()

    chain = verify_chain(custody)
    last_checkpoint = checkpoints[-1] if checkpoints else None

    return {
        "tool": "ALETHEIA",
        "generated_at": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "case": case,
        "evidence": evidence,
        "custody": custody,
        "checkpoints": checkpoints,
        "protection": protection,
        "chain": chain,
        "last_checkpoint": last_checkpoint,
        "summary": {
            "evidence_count": len(evidence),
            "verified": sum(1 for e in evidence if e["status"] == "verified"),
            "mismatched": sum(1 for e in evidence if e["status"] == "mismatch"),
            "chain_valid": chain["valid"],
        },
    }


def _e(value) -> str:
    return html.escape("" if value is None else str(value))


def render_html(data: dict) -> str:
    case = data["case"]
    chain = data["chain"]
    chain_class = "ok" if chain["valid"] else "bad"
    chain_text = "VALID" if chain["valid"] else f"BROKEN at seq {chain.get('broken_seq')}"
    ev_rows = []
    for ev in data["evidence"]:
        status = _e(ev["status"])
        ev_rows.append(
            "<tr>"
            f"<td><code>{_e(ev['id'])}</code></td>"
            f"<td>{_e(ev['label'])}</td>"
            f"<td>{int(ev['size']):,}</td>"
            f"<td><span class='pill {status}'>{status}</span></td>"
            f"<td class='mono'>{_e(ev['sha256'])}</td>"
            f"<td class='mono'>{_e(ev['blake2b'])}</td>"
            f"<td>{_e(ev['acquired_at'])}</td>"
            "</tr>"
        )
    custody_rows = []
    for ev in data["custody"]:
        custody_rows.append(
            "<tr>"
            f"<td>{_e(ev['seq'])}</td>"
            f"<td>{_e(ev['ts'])}</td>"
            f"<td>{_e(ev['actor'])}</td>"
            f"<td>{_e(ev['event'])}</td>"
            f"<td>{_e(ev['subject'])}</td>"
            f"<td class='mono'>{_e(ev['hash'][:16])}…</td>"
            "</tr>"
        )
    cp_rows = []
    for cp in data["checkpoints"]:
        result = _e(cp["result"])
        cp_rows.append(
            "<tr>"
            f"<td>{_e(cp['id'])}</td>"
            f"<td>{_e(cp['ts'])}</td>"
            f"<td>{_e(cp['entries'])}</td>"
            f"<td><span class='pill {result}'>{result}</span></td>"
            f"<td class='mono'>{_e(cp['chain_hash'][:16])}…</td>"
            "</tr>"
        )

    return f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ALETHEIA report — {_e(case['case_id'])}</title>
<style>
  :root {{ --ink:#132238; --muted:#5b6b80; --line:#dbe3ec; --teal:#0f766e; --bad:#b42318; --ok:#067647; }}
  * {{ box-sizing:border-box; }}
  body {{ margin:0; font:14px/1.55 -apple-system,"Segoe UI",Roboto,Arial,sans-serif; color:var(--ink); background:#f4f7fa; }}
  .wrap {{ max-width:1080px; margin:0 auto; padding:32px 24px 64px; }}
  header {{ display:flex; justify-content:space-between; align-items:flex-end; border-bottom:3px solid var(--ink); padding-bottom:16px; }}
  h1 {{ margin:0; font-size:24px; letter-spacing:.12em; }}
  h1 span {{ color:var(--teal); }}
  .sub {{ color:var(--muted); font-size:12px; }}
  h2 {{ font-size:14px; text-transform:uppercase; letter-spacing:.08em; margin:32px 0 10px; }}
  .grid {{ display:grid; grid-template-columns:repeat(4,1fr); gap:12px; margin-top:24px; }}
  .card {{ background:#fff; border:1px solid var(--line); border-radius:8px; padding:14px 16px; }}
  .card .k {{ color:var(--muted); font-size:11px; text-transform:uppercase; letter-spacing:.06em; }}
  .card .v {{ font-size:20px; font-weight:600; margin-top:4px; }}
  .pill {{ display:inline-block; padding:1px 8px; border-radius:999px; font-size:11px; font-weight:600; text-transform:uppercase; }}
  .pill.complete,.pill.verified,.pill.valid,.pill.ok {{ background:#e7f6ee; color:var(--ok); }}
  .pill.partial,.pill.pending {{ background:#fff4e5; color:#b54708; }}
  .pill.mismatch,.pill.failed,.pill.broken,.pill.error,.pill.bad {{ background:#fdecec; color:var(--bad); }}
  table {{ width:100%; border-collapse:collapse; background:#fff; border:1px solid var(--line); border-radius:8px; overflow:hidden; }}
  th,td {{ text-align:left; padding:8px 10px; border-bottom:1px solid var(--line); vertical-align:top; }}
  th {{ background:#eef3f8; font-size:11px; text-transform:uppercase; letter-spacing:.05em; color:var(--muted); }}
  tr:last-child td {{ border-bottom:0; }}
  .mono {{ font-family:ui-monospace,Consolas,monospace; font-size:11px; word-break:break-all; }}
  .chain {{ margin-top:20px; padding:12px 16px; border-radius:8px; font-weight:600; }}
  .chain.ok {{ background:#e7f6ee; color:var(--ok); border:1px solid #b7e4c7; }}
  .chain.bad {{ background:#fdecec; color:var(--bad); border:1px solid #f5c2c0; }}
  footer {{ margin-top:40px; color:var(--muted); font-size:11px; }}
</style>
</head>
<body><div class="wrap">
<header>
  <div><h1>ALETHEIA <span>FORENSIC REPORT</span></h1>
  <div class="sub">Generated {_e(data['generated_at'])} · offline verifiable</div></div>
  <div class="sub">Report for <strong>{_e(case['case_id'])}</strong></div>
</header>

<div class="grid">
  <div class="card"><div class="k">Examiner</div><div class="v" style="font-size:15px">{_e(case['examiner'])}</div></div>
  <div class="card"><div class="k">Evidence items</div><div class="v">{data['summary']['evidence_count']}</div></div>
  <div class="card"><div class="k">Verified</div><div class="v">{data['summary']['verified']}</div></div>
  <div class="card"><div class="k">Mismatched</div><div class="v">{data['summary']['mismatched']}</div></div>
</div>

<div class="chain {chain_class}">Custody chain: {chain_text} · {_e(chain.get('entries', 0))} entries</div>

<h2>Evidence</h2>
<table><thead><tr><th>ID</th><th>Label</th><th>Size</th><th>Status</th><th>SHA-256</th><th>BLAKE2b-256</th><th>Acquired</th></tr></thead>
<tbody>{''.join(ev_rows) or '<tr><td colspan="7">No evidence</td></tr>'}</tbody></table>

<h2>Chain of custody</h2>
<table><thead><tr><th>Seq</th><th>Time</th><th>Actor</th><th>Event</th><th>Subject</th><th>Hash</th></tr></thead>
<tbody>{''.join(custody_rows) or '<tr><td colspan="6">No events</td></tr>'}</tbody></table>

<h2>Integrity checkpoints</h2>
<table><thead><tr><th>#</th><th>Time</th><th>Entries</th><th>Result</th><th>Chain hash</th></tr></thead>
<tbody>{''.join(cp_rows) or '<tr><td colspan="5">No checkpoints</td></tr>'}</tbody></table>

<footer>ALETHEIA · Case {_e(case['case_id'])} · Source directory {_e(case['root'])} · This report is generated from the case database; recompute the chain with <code>aletheia custody-check</code> to check for inconsistent links. The hash chain is not signed or externally anchored.</footer>
</div></body></html>"""


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="Generate an ALETHEIA case report")
    ap.add_argument("--case-dir", required=True)
    ap.add_argument("--format", choices=("html", "json"), default="html")
    ap.add_argument("--out")
    args = ap.parse_args(argv)

    data = build_report(args.case_dir)
    text = render_html(data) if args.format == "html" else json.dumps(data, indent=2)

    if args.out:
        os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
        with open(args.out, "w", encoding="utf-8") as fh:
            fh.write(text)
        print(f"report written: {args.out}")
    else:
        sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
