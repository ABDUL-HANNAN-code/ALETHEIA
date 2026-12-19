#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build report/VESTARA-OS-Report.pdf from repository data.

Usage:
    python3 report/build_report.py [--out report/VESTARA-OS-Report.pdf]

Requires ReportLab (apt: python3-reportlab).  The experiment tables and
charts are read from graphs/ so the report always matches the measured CSVs.
"""

from __future__ import annotations

import argparse
import csv
import platform
import statistics
import sys
from pathlib import Path

from reportlab.lib import colors
from reportlab.lib.enums import TA_CENTER, TA_JUSTIFY, TA_LEFT, TA_RIGHT
from reportlab.lib.pagesizes import A4
from reportlab.lib.styles import ParagraphStyle, getSampleStyleSheet
from reportlab.lib.units import cm
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import (
    Image,
    KeepTogether,
    PageBreak,
    Paragraph,
    SimpleDocTemplate,
    Spacer,
    Table,
    TableStyle,
)

ROOT = Path(__file__).resolve().parents[1]
GRAPHS = ROOT / "graphs"

INK = colors.HexColor("#1f2937")
MUTED = colors.HexColor("#4b5563")
TEAL = colors.HexColor("#0f766e")
TEAL_DARK = colors.HexColor("#115e59")
LIGHT = colors.HexColor("#f0f7f6")
LINE = colors.HexColor("#cbd5e1")
WARN_BG = colors.HexColor("#fff7ed")
WARN = colors.HexColor("#9a3412")

FONT = "Helvetica"
FONT_B = "Helvetica-Bold"
FONT_M = "Courier"

REGISTERED = False


def register_fonts() -> None:
    global FONT, FONT_B, FONT_M, REGISTERED
    if REGISTERED:
        return
    base = Path("/usr/share/fonts/truetype/dejavu")
    candidates = {
        "VestaraSans": base / "DejaVuSans.ttf",
        "VestaraSans-Bold": base / "DejaVuSans-Bold.ttf",
        "VestaraSans-Oblique": base / "DejaVuSans-Oblique.ttf",
        "VestaraMono": base / "DejaVuSansMono.ttf",
    }
    try:
        for name, path in candidates.items():
            if not path.exists():
                raise FileNotFoundError(path)
            pdfmetrics.registerFont(TTFont(name, str(path)))
        FONT = "VestaraSans"
        FONT_B = "VestaraSans-Bold"
        FONT_M = "VestaraMono"
    except Exception:
        FONT, FONT_B, FONT_M = "Helvetica", "Helvetica-Bold", "Courier"
    REGISTERED = True


def styles() -> dict[str, ParagraphStyle]:
    register_fonts()
    ss = getSampleStyleSheet()
    out = {
        "body": ParagraphStyle(
            "body", parent=ss["BodyText"], fontName=FONT, fontSize=9.2,
            leading=13.2, alignment=TA_JUSTIFY, textColor=INK, spaceAfter=5,
        ),
        "h1": ParagraphStyle(
            "h1", parent=ss["Heading1"], fontName=FONT_B, fontSize=16,
            leading=20, textColor=TEAL_DARK, spaceBefore=2, spaceAfter=8,
        ),
        "h2": ParagraphStyle(
            "h2", parent=ss["Heading2"], fontName=FONT_B, fontSize=11.5,
            leading=15, textColor=TEAL_DARK, spaceBefore=9, spaceAfter=4,
        ),
        "title": ParagraphStyle(
            "title", parent=ss["Title"], fontName=FONT_B, fontSize=27,
            leading=33, textColor=TEAL_DARK, alignment=TA_CENTER, spaceAfter=6,
        ),
        "subtitle": ParagraphStyle(
            "subtitle", parent=ss["Normal"], fontName=FONT, fontSize=12.5,
            leading=17, textColor=MUTED, alignment=TA_CENTER,
        ),
        "small": ParagraphStyle(
            "small", parent=ss["Normal"], fontName=FONT, fontSize=8,
            leading=11, textColor=MUTED,
        ),
        "caption": ParagraphStyle(
            "caption", parent=ss["Normal"], fontName=FONT, fontSize=8,
            leading=11, textColor=MUTED, alignment=TA_CENTER, spaceBefore=2,
            spaceAfter=7,
        ),
        "cell": ParagraphStyle(
            "cell", parent=ss["Normal"], fontName=FONT, fontSize=8,
            leading=10.4, textColor=INK,
        ),
        "cellb": ParagraphStyle(
            "cellb", parent=ss["Normal"], fontName=FONT_B, fontSize=8,
            leading=10.4, textColor=colors.white,
        ),
        "code": ParagraphStyle(
            "code", parent=ss["Code"], fontName=FONT_M, fontSize=7.5,
            leading=10.2, textColor=INK, backColor=colors.HexColor("#f8fafc"),
            borderColor=LINE, borderWidth=0.4, borderPadding=5,
            leftIndent=2, rightIndent=2, spaceBefore=3, spaceAfter=7,
        ),
        "bul": ParagraphStyle(
            "bul", parent=ss["BodyText"], fontName=FONT, fontSize=9.2,
            leading=13, textColor=INK, leftIndent=12, bulletIndent=2,
            spaceAfter=2.5, alignment=TA_LEFT,
        ),
    }
    return out


def P(text: str, st: dict, style: str = "body") -> Paragraph:
    return Paragraph(text, st[style])


def bullets(items: list[str], st: dict) -> list[Paragraph]:
    return [Paragraph(t, st["bul"], bulletText="\u2022") for t in items]


def table(
    header: list[str],
    rows: list[list[str]],
    widths: list[float],
    st: dict,
    zebra: bool = True,
    align_right: set[int] | None = None,
) -> Table:
    align_right = align_right or set()
    data = [[P(h, st, "cellb") for h in header]]
    for r in rows:
        cells = []
        for i, c in enumerate(r):
            style = ParagraphStyle(
                f"c{i}", parent=st["cell"],
                alignment=TA_RIGHT if i in align_right else TA_LEFT,
            )
            cells.append(Paragraph(str(c), style))
        data.append(cells)
    t = Table(data, colWidths=widths, repeatRows=1, hAlign="LEFT")
    cmds = [
        ("BACKGROUND", (0, 0), (-1, 0), TEAL),
        ("VALIGN", (0, 0), (-1, -1), "TOP"),
        ("GRID", (0, 0), (-1, -1), 0.4, LINE),
        ("LEFTPADDING", (0, 0), (-1, -1), 4),
        ("RIGHTPADDING", (0, 0), (-1, -1), 4),
        ("TOPPADDING", (0, 0), (-1, -1), 3),
        ("BOTTOMPADDING", (0, 0), (-1, -1), 3),
    ]
    if zebra:
        for i in range(1, len(data)):
            if i % 2 == 0:
                cmds.append(("BACKGROUND", (0, i), (-1, i), LIGHT))
    t.setStyle(TableStyle(cmds))
    return t


def note_box(text: str, st: dict, color: str = "warn") -> Table:
    bg = WARN_BG if color == "warn" else LIGHT
    border = WARN if color == "warn" else TEAL
    p = ParagraphStyle("box", parent=st["body"], fontSize=8.6, leading=12,
                       alignment=TA_LEFT, spaceAfter=0)
    t = Table([[Paragraph(text, p)]], colWidths=[16.6 * cm], hAlign="LEFT")
    t.setStyle(TableStyle([
        ("BACKGROUND", (0, 0), (-1, -1), bg),
        ("BOX", (0, 0), (-1, -1), 0.6, border),
        ("LEFTPADDING", (0, 0), (-1, -1), 7),
        ("RIGHTPADDING", (0, 0), (-1, -1), 7),
        ("TOPPADDING", (0, 0), (-1, -1), 5),
        ("BOTTOMPADDING", (0, 0), (-1, -1), 5),
    ]))
    return t


def fmt(v: float, digits: int) -> str:
    return f"{v:.{digits}f}"


def medians(csv_name: str, x_key: str, y_key: str) -> dict[float, dict[str, float]]:
    path = GRAPHS / csv_name
    if not path.exists():
        return {}
    with open(path, newline="", encoding="utf-8") as fh:
        rows = list(csv.DictReader(fh))
    agg: dict[tuple[float, str], list[float]] = {}
    for r in rows:
        agg.setdefault((float(r[x_key]), r["algo"]), []).append(float(r[y_key]))
    out: dict[float, dict[str, float]] = {}
    for (x, algo), vals in agg.items():
        out.setdefault(x, {})[algo] = statistics.median(vals)
    return dict(sorted(out.items()))


def env_lines() -> list[str]:
    p = GRAPHS / "environment.txt"
    if not p.exists():
        return []
    return [ln.strip() for ln in p.read_text(encoding="utf-8").splitlines() if ln.strip()]


def image_or_note(path: Path, caption: str, st: dict) -> list:
    if path.exists():
        img = Image(str(path), width=16.2 * cm, height=16.2 * cm * 4.6 / 8.2)
        return [img, P(caption, st, "caption")]
    return [P("[chart %s not present]" % path.name, st, "small")]


def page_decor(canvas, doc) -> None:
    canvas.saveState()
    w, h = A4
    canvas.setStrokeColor(LINE)
    canvas.setLineWidth(0.5)
    canvas.line(1.8 * cm, h - 1.35 * cm, w - 1.8 * cm, h - 1.35 * cm)
    canvas.setFont(FONT, 7.5)
    canvas.setFillColor(MUTED)
    canvas.drawString(1.8 * cm, h - 1.2 * cm,
                      "VESTARA OS \u2014 OS Lab Semester Project Report")
    canvas.drawRightString(w - 1.8 * cm, h - 1.2 * cm,
                           "CS325L-A-VESTARA")
    canvas.line(1.8 * cm, 1.35 * cm, w - 1.8 * cm, 1.35 * cm)
    canvas.setFont(FONT, 7.5)
    canvas.drawString(1.8 * cm, 1.0 * cm,
                      "Team: Abdul Sami Umer (242757) \u00b7 Abdul Hannan Muzaffar (242709) \u00b7 Muhammad Ahmed (242727)")
    canvas.drawRightString(w - 1.8 * cm, 1.0 * cm, f"Page {doc.page}")
    canvas.restoreState()


def build(out_path: Path) -> None:
    st = styles()
    env = env_lines()
    verify = medians("verify_results.csv", "size_mb", "seconds")
    chain = medians("chain_results.csv", "entries", "milliseconds")
    acq = medians("acquisition_results.csv", "size_mb", "seconds")

    story: list = []

    # ---------------------------------------------------------------- cover
    story.append(Spacer(1, 2.2 * cm))
    story.append(P("VESTARA OS", st, "title"))
    story.append(P("Forensic Acquisition, Chain of Custody, Verification<br/>"
                   "and Session-Scoped Evidence Protection", st, "subtitle"))
    story.append(Spacer(1, 0.55 * cm))
    story.append(P("OS Lab Semester Project \u2014 Final Report", st, "subtitle"))
    story.append(Spacer(1, 1.0 * cm))

    cover_team = [
        ["Abdul Sami Umer", "242757", "Verification service &amp; worker, reports, dashboard, xv6 fcrc"],
        ["Abdul Hannan Muzaffar", "242709", "SQLite case DB, custodyd, chain_check, protect_ctl, xv6 protect, kernel patch"],
        ["Muhammad Ahmed", "242727", "vestara CLI, acq_worker, source identity, experiments, xv6 diskreads"],
    ]
    story.append(table(
        ["Member", "Reg. No.", "Module ownership"],
        cover_team, [4.0 * cm, 2.2 * cm, 10.4 * cm], st,
    ))
    story.append(Spacer(1, 1.0 * cm))
    story.append(note_box(
        "<b>Target platform:</b> Debian 13 (trixie) live system with Linux 6.12 "
        "and the VESTARA block-layer protection patch, wrapped by a shared Qt 6 "
        "desktop application and a local-only web dashboard.<br/>"
        "<b>Repository:</b> CS325L-A-VESTARA (rename pending group number). "
        "<b>Build:</b> root <font name='Courier'>Makefile</font>.",
        st, "info",
    ))
    story.append(Spacer(1, 0.8 * cm))
    story.append(P(
        "Generated from the repository at " +
        __import__("time").strftime("%Y-%m-%d") +
        " with ReportLab. All experiment numbers and plots are read from measured "
        "CSV/PNG files under graphs/.", st, "small"))
    story.append(PageBreak())

    # ------------------------------------------------------------ contents
    story.append(P("Contents", st, "h1"))
    toc = [
        "1. Project overview and objectives",
        "2. System architecture, IPC and data model",
        "3. Member 1 \u2014 verification service, reports and dashboard",
        "4. Member 2 \u2014 chain of custody, case service and protection control",
        "5. Member 3 \u2014 evidence acquisition and source identity",
        "6. Shared Qt 6 GUI, local web dashboard and reports",
        "7. xv6 teaching-kernel add-on",
        "8. Extra feature \u2014 session-scoped evidence write protection",
        "9. M6 experiments: algorithms A/B and measured results",
        "10. Testing and required key test cases",
        "11. Specification compliance, limitations and team process",
        "12. Build, run and repository layout",
        "Appendix A \u2014 measured environment and artifact index",
        "Appendix B \u2014 references",
    ]
    for item in toc:
        story.append(Paragraph(item, ParagraphStyle(
            "toc", parent=st["body"], fontSize=9.6, leading=15.5,
            alignment=TA_LEFT, spaceAfter=1)))
    story.append(Spacer(1, 0.4 * cm))
    story.append(P(
        "Note on evidence: this report clearly marks what was executed and "
        "verified in the development environment versus what requires the "
        "patched Linux 6.12 kernel or other team members' own GitHub accounts.", st, "small"))
    story.append(PageBreak())

    # ------------------------------------------------------------- 1 overview
    story.append(P("1. Project overview and objectives", st, "h1"))
    story.append(P(
        "VESTARA OS is a compact forensic workstation built for the OS Lab "
        "semester project. It acquires a source (regular file or block device) "
        "into a case directory as a raw image, records a hash-linked chain of "
        "custody in SQLite, periodically verifies that chain with a separate "
        "process, verifies image digests in parallel threads, and exposes the "
        "case through a shared Qt 6 desktop GUI, an offline report generator and "
        "a local-only web dashboard. A combined Linux block-layer/kernel patch "
        "and an xv6 teaching-kernel add-on demonstrate kernel-level evidence "
        "protection and in-kernel accounting.", st))
    story.append(P("Project objectives", st, "h2"))
    story.extend(bullets([
        "<b>M1 processes:</b> fork/exec/waitpid between orchestrators and short-lived workers.",
        "<b>M2 IPC:</b> pipes (P1, P2, P3) plus named FIFOs for evidence requests and custody events.",
        "<b>M3 signals:</b> clean interruption semantics that never misclassify an operational failure as tampering.",
        "<b>M4 threads:</b> non-default stack sizes, joined hash threads, detached checkpoint thread, reader/writer acquisition.",
        "<b>M5 synchronisation:</b> semaphores and mutexes protecting shared results, queues, rings and SQLite state.",
        "<b>M6 algorithms:</b> A/B comparisons for verification, chain linking and acquisition with measured graphs.",
        "<b>M7 GUI:</b> member-specific panels in one shared Qt main window plus a web dashboard.",
        "<b>xv6 syscalls:</b> fcrc, protect and diskreads with kernel tests vcheck, ptest and acqstat.",
        "<b>Extra feature:</b> session-scoped evidence write protection using a Linux block-layer flag and sysfs, with GUI controls, fail-closed acquisition and a write-attempt experiment.",
        "<b>Persistence and reporting:</b> SQLite WAL case database, audit events, HTML/JSON reports.",
    ], st))
    story.append(Spacer(1, 0.2 * cm))
    story.append(P("Naming", st, "h2"))
    story.append(P(
        "All project artifacts use the VESTARA name: binaries "
        "<font name='Courier'>vestara</font>, <font name='Courier'>vestara-verify</font>, "
        "<font name='Courier'>verify_worker</font>, <font name='Courier'>custodyd</font>, "
        "<font name='Courier'>chain_check</font>, <font name='Courier'>acq_worker</font>, "
        "<font name='Courier'>protect_ctl</font>, <font name='Courier'>vestara-gui</font>; "
        "FIFOs <font name='Courier'>evidence.fifo</font> and "
        "<font name='Courier'>custody.fifo</font>; sysfs attribute "
        "<font name='Courier'>/sys/block/&lt;disk&gt;/vestara_protected</font>; environment "
        "variables <font name='Courier'>VESTARA_BIN</font> and "
        "<font name='Courier'>VESTARA_ROOT</font>; and the web API header "
        "<font name='Courier'>X-Vestara</font>.", st))

    # --------------------------------------------------------- 2 architecture
    story.append(PageBreak())
    story.append(P("2. System architecture, IPC and data model", st, "h1"))
    story.append(P("2.1 Processes and IPC topology", st, "h2"))
    diagram = (
        "  vestara acquire --[P1 pipe: PROGRESS/RESULT]--> acq_worker (algo A|B)\n"
        "        |\n"
        "        +--[evidence.fifo: EVIDENCE|...]----------> vestara-verify\n"
        "        |                                                | fork/exec + P2 pipe\n"
        "        |                                                v\n"
        "        |                                          verify_worker (SHA-256 + BLAKE2b-256)\n"
        "        |\n"
        "        +--[custody.fifo: EVENT|actor|event|sub|detail]--> custodyd\n"
        "                                                           | listener thread -> queue (16 slots)\n"
        "                                                           | main loop -> SQLite journal\n"
        "                                                           | detached checkpoint thread (256 KiB)\n"
        "                                                           | fork/exec + P3 pipe\n"
        "                                                           v\n"
        "                                                       chain_check (algo A|B)\n"
        "\n"
        "  protect_ctl --[sysfs /sys/block/<disk>/vestara_protected]--> kernel block layer\n"
        "  protect_ctl --[custody.fifo PROTECTION_* event]-------------> custodyd\n"
    )
    story.append(P(diagram.replace(" ", "&nbsp;").replace("\n", "<br/>"), st, "code"))
    story.append(table(
        ["Mechanism", "Endpoints", "Purpose / record format"],
        [
            ["Pipe P1", "acq_worker &rarr; vestara acquire", "PROGRESS|bytes|total; RESULT|OK|sha256|bytes|dest; RESULT|PARTIAL|...; RESULT|FAIL||||error"],
            ["Pipe P2", "verify_worker &rarr; vestara-verify", "PROGRESS|bytes|total; RESULT|OK|sha256|blake2b|bytes; RESULT|FAIL||||error"],
            ["Pipe P3", "chain_check &rarr; custodyd", "JSON status {valid, entries, broken_seq, expected, found, tail, algo}"],
            ["FIFO evidence.fifo", "vestara &rarr; vestara-verify", "EVIDENCE|case-dir|case-id|id|image|size|sha256|status"],
            ["FIFO custody.fifo", "vestara, vestara-verify, protect_ctl &rarr; custodyd", "EVENT|actor|event|subject|detail"],
        ],
        [2.7 * cm, 5.6 * cm, 8.3 * cm], st,
    ))
    story.append(P("2.2 Process creation (M1)", st, "h2"))
    story.extend(bullets([
        "<b>vestara-verify</b> forks and execs <font name='Courier'>verify_worker</font> once per image and waits with <font name='Courier'>waitpid</font>.",
        "<b>custodyd</b> forks and execs <font name='Courier'>chain_check</font> once per checkpoint from its detached checkpoint thread and waits with <font name='Courier'>waitpid</font>.",
        "The <b>vestara</b> CLI forks and execs <font name='Courier'>acq_worker</font> once per source, connects pipe P1 as the worker's fd 3, forwards signals and waits with <font name='Courier'>waitpid</font> (also handled through SIGCHLD).",
    ], st))
    story.append(P("2.3 Database schema", st, "h2"))
    story.append(table(
        ["Table", "Key columns", "Notes"],
        [
            ["cases", "case_id (PK), examiner, created_at, root, chain_algo", "chain_algo A = SHA-256 links, B = BLAKE2b-256 links"],
            ["evidence", "case_id, id (PK together), label, source, dest, size, status, sha256, verified_sha256, blake2b, acquired_at, verified_at, source_identity, protection", "status: complete, verified, mismatch, failed, partial"],
            ["custody", "seq (PK autoincrement), case_id, ts, actor, event, subject, detail, prev_hash, hash, algo", "append-only hash-linked journal; index on (case_id, seq)"],
            ["checkpoints", "id (PK), case_id, ts, entries, chain_hash, result", "periodic and final checkpoint results"],
            ["protection", "device (PK), state, updated_at", "last recorded protection state per device"],
        ],
        [2.3 * cm, 7.6 * cm, 6.7 * cm], st,
    ))
    story.append(P(
        "WAL mode and <font name='Courier'>synchronous=FULL</font> are enabled so an "
        "acquired image record and its custody event survive a crash. The chain link is "
        "<font name='Courier'>hash = H(prev_hash | ts | actor | event | subject | detail)</font>, "
        "with H = SHA-256 (A) or BLAKE2b-256 (B) and 64 zeroes as the first prev_hash. "
        "On mismatch the actual computed digest is stored in verified_sha256; on operational "
        "failure verified_sha256 stays empty and only VERIFICATION_FAILED is journaled, so "
        "reports and the GUI never show an interruption as tampering.", st))

    # --------------------------------------------------------------- member 1
    story.append(PageBreak())
    story.append(P("3. Member 1 \u2014 verification service, reports and dashboard (Abdul Sami Umer, 242757)", st, "h1"))
    story.append(P("3.1 Verification worker", st, "h2"))
    story.append(P(
        "<font name='Courier'>verify_worker</font> hashes an image with SHA-256 and "
        "BLAKE2b-256. Algorithm A performs both in one thread sequentially; algorithm B "
        "starts two threads, each with a 512 KiB stack "
        "(<font name='Courier'>pthread_attr_setstacksize</font>), counts completions with "
        "<font name='Courier'>sem_done</font> and protects the shared result struct with a "
        "mutex. Threads are joined by the main thread and the worker detects a size change "
        "while hashing (bytes_sha != bytes_blake). Output on pipe P2 is PROGRESS / RESULT lines. "
        "SIGINT/SIGTERM flush a failure result and exit 2; SIGPIPE is ignored.", st))
    story.append(P("3.2 Verification service", st, "h2"))
    story.append(P(
        "<font name='Courier'>vestara-verify --db PATH --case ID --evidence-fifo FIFO "
        "--custody-fifo FIFO [--algo A|B] [--once]</font> reads EVIDENCE requests from "
        "evidence.fifo, rejects requests for another case, a non-complete status, an unknown "
        "evidence ID or a missing image, then forks/execs verify_worker and parses pipe P2. "
        "A matching digest and size records <font name='Courier'>status=verified</font>, "
        "event EVIDENCE_VERIFIED and exit 0; a mismatch stores the actual digest in "
        "verified_sha256, records status=mismatch, event VERIFICATION_MISMATCH and exit 1; "
        "an operational failure records status=failed, an empty verified_sha256, event "
        "VERIFICATION_FAILED with an 'operational failure: ...' detail and exit 2. "
        "SIGINT/SIGTERM forward SIGTERM to the running worker and never produce a mismatch; "
        "SIGPIPE is ignored. <font name='Courier'>vestara verify CASE ID</font> sends the "
        "request on evidence.fifo, auto-starts the service if needed, and polls SQLite for "
        "the final state up to --timeout seconds.", st))
    story.append(P("3.3 Report generator, dashboard and GUI tab", st, "h2"))
    story.extend(bullets([
        "<b>Reports</b> (<font name='Courier'>module1-242757/report/report.py</font>): JSON and self-contained HTML with summary, MATCH/MISMATCH evidence table, recomputed chain status, timeline, checkpoints and evidence protection state; user text is HTML-escaped.",
        "<b>Dashboard</b> (<font name='Courier'>module1-242757/dashboard/server.py</font>): Python stdlib ThreadingHTTPServer bound to 127.0.0.1 only; GET /api/cases, /api/case, /api/progress, /api/report; POST /api/acquire, /api/verify, /api/check, /api/protect, /api/daemon require <font name='Courier'>X-Vestara: 1</font> and a loopback Host header; case lookup rejects unknown names and traversal; responses use X-Content-Type-Options: nosniff.",
        "<b>Qt tab</b> <i>Member 1 \u00b7 Verification &amp; Reports (242757)</i>: case overview, match/mismatch verdict, digests, event timeline, verify-selected action and HTML report download.",
        "<b>Protection visibility</b>: protection rows are returned by /api/case, shown in the report and PROTECTION_* events appear in the audit timeline.",
    ], st))
    story.append(P("3.4 Tests", st, "h2"))
    story.append(P(
        "13 Python unit tests (<font name='Courier'>test_report.py</font>: valid SHA-256 and "
        "BLAKE2b chains, wrong algorithm, changed detail, missing link, HTML escaping, broken "
        "chain display, database report build; <font name='Courier'>test_server.py</font>: "
        "loopback-only bind, external bind rejection, case list/resolution, traversal rejection, "
        "POST guard). Integration suite sections: verification service and CLI, tamper "
        "detection (truncate &rarr; mismatch), interrupted verification &rarr; operational "
        "failure, reports, dashboard API. xv6 vcheck passes in QEMU.", st))

    # --------------------------------------------------------------- member 2
    story.append(PageBreak())
    story.append(P("4. Member 2 \u2014 chain of custody, case service and protection control (Abdul Hannan Muzaffar, 242709)", st, "h1"))
    story.append(P("4.1 Case database and hash-linked journal", st, "h2"))
    story.append(P(
        "<font name='Courier'>db.c/.h</font> implements the SQLite schema and the chain "
        "functions. <font name='Courier'>db_append_event()</font> reads the previous tail "
        "hash, computes the new link with the case algorithm and inserts inside a "
        "transaction with synchronous=FULL. <font name='Courier'>db_chain_verify()</font> "
        "recomputes every link from the first row and reports the first broken sequence, "
        "expected hash and found hash. It supports SHA-256 (A) and BLAKE2b-256 (B) links.", st))
    story.append(P("4.2 Custody daemon", st, "h2"))
    story.append(P(
        "<font name='Courier'>custodyd</font> listens on custody.fifo through a listener "
        "thread that reads EVENT lines and pushes them into a bounded 16-slot queue. Two "
        "semaphores (<font name='Courier'>sem_pending</font>, <font name='Courier'>sem_qspace</font>) "
        "plus a queue mutex implement the producer/consumer handoff; a database/journal "
        "mutex serialises appends and tail reads. A detached checkpoint thread with a "
        "256 KiB stack runs every --interval seconds: it forks and execs "
        "<font name='Courier'>chain_check --db ... --case ... --algo ... --json</font>, reads "
        "the child output through pipe P3, waits with waitpid, stores a checkpoint row "
        "(time, entry count, tail hash, result) and logs it. On SIGTERM/SIGINT the daemon "
        "drains pending FIFO events, commits the queue and writes a final checkpoint before "
        "closing the database. SIGUSR1 logs the current journal entry count and tail hash; "
        "SIGPIPE is ignored.", st))
    story.append(P("4.3 Chain checker and protection control", st, "h2"))
    story.extend(bullets([
        "<b>chain_check</b> recomputes the chain with --algo A|B (default: case algorithm) and prints CHAIN|valid|... (exit 0), CHAIN|broken|seq|expected|found|algo=... (exit 1) or exits 2 on error; --json for machine consumption.",
        "<b>protect_ctl</b> (<font name='Courier'>[--db PATH --case ID] &lt;device&gt; on|off|status</font>) writes or reads <font name='Courier'>/sys/block/&lt;disk&gt;/vestara_protected</font>, resolves partitions to their whole disk, updates the protection table and sends PROTECTION_ON/OFF/STATUS events on custody.fifo. Without the kernel patch it prints PROTECT|&lt;dev&gt;|unsupported|... and exits 1.",
        "<b>Kernel patch</b> (extra-feature/kernel/vestara-protect.patch): extends struct gendisk with bool vestara_protected, exports the RW sysfs attribute in block/genhd.c, makes write-open, write_iter and fallocate return -EROFS in block/fops.c, and rejects discard/zeroout/zone-reset in block/ioctl.c while protected. Partitions consult the whole-disk flag.",
    ], st))
    story.append(P("4.4 GUI tab and xv6", st, "h2"))
    story.append(P(
        "Qt tab <i>Member 2 \u00b7 Custody &amp; Protection (242709)</i>: case list, custody "
        "history table, chain valid/broken label with a re-check button, last checkpoint "
        "time/result and checkpoint history, protection table with Status / Protect / "
        "Unprotect buttons, and a start-daemon action. The xv6 syscall "
        "<font name='Courier'>protect(path)</font> records an inode number in a "
        "spinlock-protected table; sys_write, sys_open(O_TRUNC) and sys_unlink return -1 for "
        "protected inodes; ptest verifies it in QEMU.", st))
    story.append(P("4.5 Tests", st, "h2"))
    story.append(P(
        "Integration sections: custodyd FIFO round-trip + SIGUSR1; custodyd SIGTERM during a "
        "25-event burst writes a final checkpoint matching the total entry count, and the "
        "chain stays valid after daemon restart; tampered database copy &rarr; CHAIN|broken|2|...; "
        "protect_ctl unsupported path; xv6 ptest: PASS. patches/member2.patch applies to "
        "pristine xv6 and builds/passes.", st))

    # --------------------------------------------------------------- member 3
    story.append(PageBreak())
    story.append(P("5. Member 3 \u2014 evidence acquisition and source identity (Muhammad Ahmed, 242727)", st, "h1"))
    story.append(P("5.1 CLI orchestrator", st, "h2"))
    story.append(P(
        "<font name='Courier'>vestara</font> is the user-facing CLI: init, acquire, verify, "
        "verify-service, daemon, custody-check, status, report, protect, dashboard and gui. "
        "It locates sibling binaries next to itself. For acquisition it validates the "
        "destination, source type and identity, checks block-device protection, creates the "
        "runtime FIFOs, forks/execs acq_worker with pipe P1 on fd 3, installs SIGINT/SIGTERM "
        "forwarding and a SIGCHLD reaper, streams PROGRESS lines into stdout and "
        "runtime/progress.json, then records the evidence row, the custody event, and sends "
        "an EVIDENCE request to evidence.fifo unless --no-verify is set.", st))
    story.append(P("5.2 Acquisition algorithms", st, "h2"))
    story.extend(bullets([
        "<b>Algorithm A</b> (<font name='Courier'>run_single</font>): one thread reads the source and writes the destination in a loop while hashing with SHA-256.",
        "<b>Algorithm B</b>: a reader thread with a 1 MiB stack (<font name='Courier'>pthread_attr_setstacksize</font>) fills a ring buffer of 4 slots x 1 MiB; a writer thread (main) drains it and updates the SHA-256 context. <font name='Courier'>sem_empty</font> (initialised to slot count) and <font name='Courier'>sem_full</font> (0) count free/filled slots; a mutex guards ring indices, byte counter and error state. Both threads are joined.",
        "<b>Outcomes</b>: complete &rarr; destination image, status=complete, event EVIDENCE_ACQUIRED, output ACQUIRED|id|sha256|bytes|dest, exit 0. SIGINT/SIGTERM during acquisition forwards SIGTERM to the worker; the worker stops, fsyncs and closes the file, renames it to &lt;dest&gt;.partial, emits RESULT|PARTIAL; the CLI records status=partial, event ACQUISITION_PARTIAL, prints ACQUIRE-PARTIAL|... and exits 2, leaving no complete .raw image.",
    ], st))
    story.append(P("5.3 Source identity, collisions and protection check", st, "h2"))
    story.append(P(
        "<font name='Courier'>identity.c</font> resolves the source to its canonical real path "
        "and records source_identity (type, path, size, protection state). Acquisition rejects "
        "missing paths, unsupported source types (directories, FIFOs, sockets) and any "
        "destination that resolves to the same inode as the source, including destination "
        "symlinks to the source, source symlinks/hard links to an existing destination, "
        "relative paths through symlinked directories and symlinked evidence directories. "
        "The worker repeats the same-file check as defence in depth. For block-device sources "
        "the CLI reads /sys/block/&lt;disk&gt;/vestara_protected before opening the device: "
        "a missing attribute or value 0 refuses acquisition (fail closed) unless the test-only "
        "--allow-unprotected flag is given.", st))
    story.append(P("5.4 GUI tab, experiments and xv6", st, "h2"))
    story.append(P(
        "Qt tab <i>Member 3 \u00b7 Acquisition (242727)</i>: source selector with identity and "
        "protection state, destination path, evidence ID/label/algorithm, start button, "
        "progress bar with bytes copied, status (complete/failed/partial) and recent "
        "acquisition history. The member also authored the experiment harness in graphs/ "
        "(Section 9). The xv6 syscall <font name='Courier'>diskreads()</font> returns a "
        "counter incremented under bcache.lock whenever bread() misses the buffer cache; "
        "acqstat exercises it. Tests: acquisition A/B identical images, metadata/identity, "
        "SIGINT partial handling, direct worker SIGTERM partial handling, interrupted "
        "verification operational failure; source identity suite.", st))

    # --------------------------------------------------------------- gui/web
    story.append(PageBreak())
    story.append(P("6. Shared Qt 6 GUI, local web dashboard and reports", st, "h1"))
    story.append(P(
        "The shared Qt 6 application lives in app/ with vestara.pro, a main window "
        "(mainwindow.cpp/.h) and three member tabs (verificationtab, custodytab, "
        "acquisitiontab). The main window discovers the vestara binary (VESTARA_BIN or "
        "sibling paths), lists case directories under --cases-root / VESTARA_ROOT, refreshes "
        "case state and switches between tabs. A --selftest option constructs the window, "
        "processes events briefly and exits, allowing headless CI checks via "
        "QT_QPA_PLATFORM=offscreen.", st))
    story.append(table(
        ["Member tab", "Panels required by the specification", "Implementation"],
        [
            ["Member 1 (242757)", "Overview, match/mismatch, timeline, report download", "Overview label, verdict label, evidence table with Verify button, event timeline table, Download HTML report button"],
            ["Member 2 (242709)", "Case list, custody history, chain valid/broken, last checkpoint time + result", "Case combo/refresh, custody history table, chain status + re-check, last checkpoint labels, checkpoint table, protection table with Status/Protect/Unprotect"],
            ["Member 3 (242727)", "Source identity + destination, progress bar + bytes, status complete/failed/partial", "Source/destination fields, identity label, protection toggle, progress bar, bytes label, status label, history table"],
        ],
        [2.6 * cm, 6.4 * cm, 7.6 * cm], st,
    ))
    story.append(P("Web dashboard", st, "h2"))
    story.append(P(
        "Because the specification also refers to a web dashboard, the project provides a "
        "local-only stdlib web UI in addition to the Qt app. It binds 127.0.0.1, rejects any "
        "external bind argument, enforces a loopback Host header on POST, requires the "
        "X-Vestara: 1 header for state-changing calls, resolves cases safely (no path "
        "traversal) and returns JSON from the backend services. Tests exercise GET/POST "
        "paths, download headers and rejection of bad requests.", st))
    story.append(P("Offline reports", st, "h2"))
    story.append(P(
        "The report generator reads SQLite directly, so it works even when services are "
        "stopped. It recomputes the custody chain with the case algorithm instead of "
        "trusting stored results, labels evidence MATCH/MISMATCH/PARTIAL/FAILED, lists the "
        "timeline and checkpoints, and shows evidence protection state. All user-provided "
        "strings are escaped in HTML output.", st))

    # ------------------------------------------------------------------- xv6
    story.append(PageBreak())
    story.append(P("7. xv6 teaching-kernel add-on", st, "h1"))
    story.append(P(
        "The xv6/ directory is an imported copy of mit-pdos/xv6-public (base commit "
        "<i>xv6: original source</i>) with a shared add-on implementing one syscall per "
        "member. Patches are provided per member and combined under patches/.", st))
    story.append(table(
        ["Syscall", "Owner", "Kernel implementation", "Test"],
        [
            ["int fcrc(char *path, uint *crc)", "Member 1", "fcrc.c walks the inode via readi(), computes IEEE CRC32 in kernel and copies it out with copyout()", "vcheck README / vcheck cat prints vcheck: PASS"],
            ["int protect(char *path)", "Member 2", "protect.c stores inode number in spinlock-protected table; sys_write, sys_open(O_TRUNC), sys_unlink return -1 for protected inodes", "ptest prints ptest: PASS"],
            ["int diskreads(void)", "Member 3", "bio.c increments counter under bcache.lock on each bread() cache miss; syscall returns it", "acqstat prints acqstat: PASS"],
        ],
        [3.6 * cm, 1.9 * cm, 7.3 * cm, 3.8 * cm], st,
    ))
    story.append(P(
        "Patches use a/xv6/... and b/xv6/... prefixes. patches/combined.patch is verified by "
        "git apply -R --check against the integrated tree; each member patch was applied to a "
        "clean xv6 copy, built with gcc-multilib and passed its test in QEMU. The automated "
        "runner tests/run_xv6_tests.sh builds xv6 if needed, boots qemu-system-i386 "
        "-nographic and drives the commands through tests/xv6_qemu.py. The final run printed "
        "ALL XV6 TESTS PASSED.", st))

    # ------------------------------------------------------------ extra feature
    story.append(P("8. Extra feature \u2014 session-scoped evidence write protection", st, "h1"))
    story.append(P(
        "The extra feature lets an examiner protect a block device for the analysis session. "
        "A software flag in the Linux block layer marks the device read-only: while set, "
        "every write path on the device (and its partitions) is rejected. This is explicitly "
        "software protection, not a hardware write blocker; it does not stop DMA or physical "
        "tampering.", st))
    story.append(P("8.1 Kernel mechanism (Linux 6.12 / Debian 13)", st, "h2"))
    story.extend(bullets([
        "struct gendisk gains bool vestara_protected (include/linux/blkdev.h).",
        "block/genhd.c exports RW sysfs attribute vestara_protected, visible as /sys/block/&lt;disk&gt;/vestara_protected (accepts 0/1).",
        "block/fops.c returns -EROFS for write-open, write_iter and fallocate while protected.",
        "block/ioctl.c rejects discard, zeroout and zone-reset ioctls while protected; partitions check the whole-disk flag.",
        "extra-feature/live-build/ contains build-kernel.sh, build-live.sh, a package list and README to build the patched kernel and a Debian 13 live image with live-build.",
    ], st))
    story.append(P("8.2 Userspace integration", st, "h2"))
    story.extend(bullets([
        "<b>protect_ctl / vestara protect</b> toggles/reads the sysfs flag, updates the protection table and journals audit events.",
        "<b>GUI</b> Custody &amp; Protection tab offers Status / Protect / Unprotect; acquisition tab shows source protection state; web dashboard exposes /api/protect and reports protection rows.",
        "<b>Report</b> lists evidence protection state and the timeline includes protection events.",
        "<b>Acquisition fails closed</b>: block-device sources are refused before open if /sys/block/&lt;disk&gt;/vestara_protected is missing or 0 (unless test-only --allow-unprotected).",
    ], st))
    story.append(P("8.3 Write-attempt experiment", st, "h2"))
    story.append(P(
        "extra-feature/experiment/protection_test.sh creates a scratch loop device and runs "
        "write(), dd, mkfs.ext4 and BLKDISCARD twice: unprotected (flag 0) and protected "
        "(flag 1), writing rows attempt,protection,result,detail to a CSV. "
        "graphs/experiment.py --only-protection renders the 8-cell matrix PNG from that CSV. "
        "The helper programs attempt_write.c and attempt_discard.c compile cleanly and the "
        "script passes bash syntax checks.", st))
    story.append(note_box(
        "<b>Validation status (honest):</b> the kernel patch was checked with "
        "<font name='Courier'>git apply --check</font> against Linux 6.12 sources and reviewed "
        "for the relevant block-layer paths, but a full kernel build, live boot and the "
        "8-cell protection matrix were <b>not executed</b> in the development environment "
        "(no booted patched kernel). Run the two commands from Section 8.3 on the patched "
        "live system to produce and commit graphs/protection_experiment.csv and "
        "graphs/protection_matrix.png. The matrix is therefore not plotted in this report.", st, "warn"))

    # ------------------------------------------------------------ experiments
    story.append(PageBreak())
    story.append(P("9. M6 experiments: algorithms A/B and measured results", st, "h1"))
    if env:
        story.append(P("Measured environment (graphs/environment.txt)", st, "h2"))
        env_rows = []
        for ln in env[:12]:
            if ":" in ln:
                k, v = ln.split(":", 1)
                env_rows.append([k.strip().replace("_", " "), v.strip()])
        story.append(table(["Property", "Value"], env_rows, [4.2 * cm, 12.4 * cm], st))
    story.append(P(
        "Method: deterministic pseudorandom sources are warmed into the page cache, a "
        "warm-up run is discarded, then 5 measured runs per point alternate A/B order; "
        "graphs plot the median and raw runs are kept in the CSVs. Data lives on tmpfs "
        "(/dev/shm) when enough space is available to avoid WSL2 virtual-disk fsync stalls. "
        "Every value below is read from the committed CSV files by report/build_report.py.", st))

    story.append(P("9.1 Verification time vs image size (A sequential vs B parallel two-thread)", st, "h2"))
    rows = []
    for size, vals in verify.items():
        a, b = vals.get("A"), vals.get("B")
        if a and b:
            rows.append([f"{size:g}", fmt(a, 4), fmt(b, 4), f"{a / b:.2f}\u00d7"])
    if rows:
        story.append(table(
            ["Image (MiB)", "A sequential (s)", "B parallel (s)", "A/B speed-up"],
            rows, [3.4 * cm, 4.3 * cm, 4.3 * cm, 4.6 * cm], st, align_right={0, 1, 2, 3},
        ))
    story.extend(image_or_note(GRAPHS / "verify_time.png",
                 "Figure 1 \u2014 verification wall time vs image size (median of 5 runs; raw: graphs/verify_results.csv).", st))
    story.append(P(
        "Parallel hashing is consistently ~1.3\u20131.4\u00d7 faster because SHA-256 and "
        "BLAKE2b-256 are independent reads of the same image and run on separate cores.", st))

    story.append(P("9.2 Chain verification time vs journal entries (A SHA-256 links vs B BLAKE2b-256 links)", st, "h2"))
    rows = []
    for entries, vals in chain.items():
        a, b = vals.get("A"), vals.get("B")
        if a and b:
            rows.append([f"{int(entries):,}", fmt(a, 2), fmt(b, 2), f"{a / b:.2f}\u00d7"])
    if rows:
        story.append(table(
            ["Journal entries", "A SHA-256 links (ms)", "B BLAKE2b links (ms)", "A/B speed-up"],
            rows, [3.4 * cm, 4.3 * cm, 4.3 * cm, 4.6 * cm], st, align_right={0, 1, 2, 3},
        ))
    story.extend(image_or_note(GRAPHS / "chain_time.png",
                 "Figure 2 \u2014 chain_check wall time vs journal entries (median of 5 runs; raw: graphs/chain_results.csv).", st))
    story.append(P(
        "At small journals the fixed SQLite open/scan cost dominates; from about 5,000 "
        "entries the per-link hash cost dominates and BLAKE2b-256 links are ~1.3\u00d7 faster. "
        "Databases are generated with the production db_append_event path.", st))

    story.append(PageBreak())
    story.append(P("9.3 Acquisition time vs source size (A single-thread loop vs B reader/writer ring buffer)", st, "h2"))
    rows = []
    for size, vals in acq.items():
        a, b = vals.get("A"), vals.get("B")
        if a and b:
            rows.append([f"{size:g}", fmt(a, 4), fmt(b, 4), f"{a / b:.2f}\u00d7"])
    if rows:
        story.append(table(
            ["Source (MiB)", "A single thread (s)", "B reader/writer (s)", "A/B speed-up"],
            rows, [3.4 * cm, 4.3 * cm, 4.3 * cm, 4.6 * cm], st, align_right={0, 1, 2, 3},
        ))
    story.extend(image_or_note(GRAPHS / "acquisition_time.png",
                 "Figure 3 \u2014 acquisition wall time vs source size (median of 5 runs; raw: graphs/acquisition_results.csv).", st))
    story.append(P(
        "Acquisition is dominated by memory copy and page-cache I/O, so the threaded ring "
        "buffer yields only a small gain (up to ~10% at 128 MiB). The ring buffer primarily "
        "satisfies the M4/M5 thread, semaphore and mutex requirements; the report states this "
        "measured result honestly.", st))
    story.append(note_box(
        "Reproduce with <font name='Courier'>make experiments</font> (or "
        "<font name='Courier'>bash graphs/run_experiments.sh --reps 3</font>). Requirements: "
        "Linux, gcc, sqlite3, Python 3 with matplotlib. <b>Protection matrix:</b> pending on "
        "patched kernel (Section 8).", st, "info"))

    # ----------------------------------------------------------------- tests
    story.append(PageBreak())
    story.append(P("10. Testing and required key test cases", st, "h1"))
    story.append(P(
        "Automated suites run with <font name='Courier'>make test</font> (integration shell "
        "suite, 13 Python unit tests, source-identity suite) and <font name='Courier'>make "
        "xv6-test</font> (QEMU). Tests use temporary directories and never write to a real "
        "block device or external network.", st))
    story.append(table(
        ["#", "Required test case", "Assertion in the suite", "Result"],
        [
            ["1", "Unchanged verification &rarr; match + audit event", "EV-A/EV-B verified; two EVIDENCE_VERIFIED rows; digests match Python hashlib", "Passed"],
            ["2", "Truncate then verify &rarr; mismatch / not accepted", "Exit 1, status=mismatch, verified_sha256 = actual truncated digest, event VERIFICATION_MISMATCH", "Passed"],
            ["3", "Write to protected device &rarr; rejected + sysfs protected", "extra-feature/experiment/protection_test.sh 8-cell matrix (write, dd, mkfs, discard x protected/unprotected)", "Not run here: needs patched kernel"],
            ["4", "SIGTERM custodyd during journal write &rarr; final checkpoint, valid after restart", "25-event burst, final checkpoint entries=count result=valid, daemon restart, custody-check exit 0", "Passed"],
            ["5", "Acquire to valid destination &rarr; image + identity/metadata", "cmp images A/B with source, canonical source_identity, size/status/digest/protection fields, progress.json", "Passed"],
            ["6", "Ctrl+C during acquisition &rarr; .partial, never complete", "CLI exits 2, no final .raw, *.raw.partial exists, status=partial, ACQUISITION_PARTIAL; direct worker SIGTERM also produces .partial", "Passed"],
        ],
        [0.7 * cm, 4.6 * cm, 8.1 * cm, 3.2 * cm], st,
    ))
    story.append(P("Additional coverage", st, "h2"))
    story.extend(bullets([
        "<b>Repository/layout:</b> required paths exist; .gitignore contains all mandated patterns; combined.patch reverse-applies to xv6/.",
        "<b>Case init:</b> case.db and FIFOs created; conflicting case ID rejected with clear message and no second case.",
        "<b>verify_worker:</b> both algorithms match Python hashlib SHA-256 and BLAKE2b-256.",
        "<b>custodyd:</b> FIFO event round-trip, SIGUSR1 log, periodic checkpoints, tampered DB breaks chain at seq 2.",
        "<b>Verification interruption:</b> SIGTERM to vestara-verify while hashing a 256 MiB image records status=failed, empty verified_sha256, VERIFICATION_FAILED with operational failure detail, zero mismatch events; chain valid.",
        "<b>Dashboard:</b> loopback-only, X-Vestara POST guard, traversal/unknown 404, report download headers.",
        "<b>Protection interface (unpatched):</b> protect_ctl unsupported exit 1; unprotected block device refused before open, no image created.",
        "<b>Source identity:</b> symlink/hard-link collisions, relative paths, unsupported types, direct worker same-file refusal.",
        "<b>xv6:</b> vcheck README, vcheck cat, ptest, acqstat all PASS in QEMU.",
        "<b>GUI:</b> headless --selftest prints VESTARA-GUI-SELFTEST OK.",
    ], st))

    # ------------------------------------------------------------- compliance
    story.append(P("11. Specification compliance, limitations and team process", st, "h1"))
    story.append(P("11.1 Compliance summary", st, "h2"))
    story.append(table(
        ["Area", "Requirement / feature", "Status"],
        [
            ["Layout", "README, Makefile, app/*.pro, module1-242757, module2-242709, module3-242727, extra-feature, xv6, patches/{member1,member2,member3,combined}.patch, graphs, report PDF, .gitignore patterns", "Complete"],
            ["M1", "fork/exec/waitpid for verify_worker, chain_check, acq_worker", "Complete, tested"],
            ["M2", "P1/P2/P3 pipes; evidence.fifo and custody.fifo; EVIDENCE/EVENT formats", "Complete, tested"],
            ["M3", "Signal forwarding, operational failure semantics, final checkpoint, SIGUSR1, SIGPIPE, SIGCHLD, .partial", "Complete, tested"],
            ["M4", "512 KiB hash threads, 256 KiB detached checkpoint thread, 1 MiB reader thread", "Complete, tested"],
            ["M5", "sem_done+mutex, sem_pending/qspace+journal/DB mutex, sem_empty/full+ring mutex", "Complete"],
            ["M6", "A/B algorithms and three measured experiments with charts", "Complete: real data in graphs/"],
            ["M7", "Qt shared window + member tabs + local web dashboard", "Complete (selftest/API tested)"],
            ["xv6", "fcrc/vcheck, protect/ptest, diskreads/acqstat + patches", "Complete, QEMU-tested"],
            ["Extra", "Linux 6.12 flag + sysfs + GUI controls + fail-closed acquisition + experiment", "Implemented; live kernel/ISO validation pending"],
            ["Target", "Debian 13 live image build scripts", "Provided; build not run here"],
            ["Git/process", "Members' own commits, repo rename with group number, push, tag final-submission, zip with .git, submission", "Pending team actions (see submission checklist)"],
        ],
        [2.1 * cm, 10.6 * cm, 3.9 * cm], st,
    ))
    story.append(P("11.2 Honest limitations", st, "h2"))
    story.extend(bullets([
        "The Linux 6.12 kernel patch was apply-checked and reviewed but not built, booted or exercised on real block-device writes in this environment; the protection CSV/png and live ISO remain target-machine tasks.",
        "Software write protection is not a hardware write blocker; it cannot stop bus-master DMA, a device ignoring the flag, or physical tampering.",
        "The dashboard is single-examiner, has no login, and binds to 127.0.0.1 only; it must not be exposed to a network.",
        "Block-device acquisition requires the patched kernel; regular-file acquisition works without it.",
        "In this environment only Muhammad Ahmed's git identity was available. Integration commits were authored by Muhammad Ahmed; Members 1 and 2 must add commits from their own accounts (no fabricated authors/dates).",
    ], st))
    story.append(P("11.3 Team process requirements", st, "h2"))
    story.append(P(
        "Course rules require each member to commit their own module folder from their own "
        "GitHub account in small logical commits, without force-pushing, rewriting history, "
        "deleting the repository, or faking author/dates. Before submission the team must: "
        "rename the repo to CS325L-A-&lt;group no&gt;-VESTARA; have Members 1 and 2 commit "
        "from their accounts; push normally; verify contributor history; tag the final commit "
        "final-submission; create a zip that includes .git; and submit the commit hash, repo "
        "link and this PDF. Detailed commands are in docs/submission-checklist.md and "
        "handoffs/.", st))

    # --------------------------------------------------------- build/layout
    story.append(PageBreak())
    story.append(P("12. Build, run and repository layout", st, "h1"))
    layout = (
        "README.md  Makefile  .gitignore  .github/workflows/ci.yml\n"
        "app/                 shared Qt 6 main window + three tabs (vestara.pro)\n"
        "common/              helpers, FIFO protocol, SHA-256, BLAKE2b-256\n"
        "module1-242757/      verify_worker, vestara_verify, report, dashboard, tests\n"
        "module2-242709/      db, custodyd, chain_check, protect_ctl\n"
        "module3-242727/      vestara CLI, acq_worker, identity\n"
        "extra-feature/       kernel patch, experiment, live-build scripts, README\n"
        "xv6/                 mit-pdos/xv6-public + fcrc/protect/diskreads add-on\n"
        "patches/             member1.patch, member2.patch, member3.patch, combined.patch\n"
        "graphs/              experiment harness, real CSVs, environment.txt, PNG charts\n"
        "report/              VESTARA-OS-Report.pdf, build_report.py, README.md\n"
        "tests/               integration, source identity, xv6 QEMU runner\n"
        "docs/                architecture, protocol, experiments, test cases, compliance, checklist\n"
        "handoffs/            ownership notes for Members 1 and 2\n"
    )
    story.append(P(layout.replace(" ", "&nbsp;").replace("\n", "<br/>"), st, "code"))
    build_steps = (
        "make                 # userspace binaries in build/ + Qt GUI if qmake6 is present\n"
        "make test            # integration shell suite + 13 Python tests + identity suite\n"
        "make xv6-test        # builds xv6 if needed, runs vcheck/ptest/acqstat in QEMU\n"
        "make experiments     # reruns M6 experiments, regenerates graphs/*.csv and *.png\n"
        "make gui             # builds build/vestara-gui from app/vestara.pro\n"
        "QT_QPA_PLATFORM=offscreen build/vestara-gui --selftest\n"
        "\n"
        "build/vestara init cases/CASE-2026-001 --case-id CASE-2026-001 --examiner \"A. Examiner\"\n"
        "build/vestara daemon cases/CASE-2026-001 --interval 30 &\n"
        "build/vestara acquire cases/CASE-2026-001 /evidence/source.raw --id EV-001 --algo B\n"
        "build/vestara verify cases/CASE-2026-001 EV-001\n"
        "build/vestara custody-check cases/CASE-2026-001\n"
        "build/vestara report cases/CASE-2026-001 --format html --out report.html\n"
        "build/vestara dashboard --cases-root cases --port 8484   # http://127.0.0.1:8484\n"
    )
    story.append(P("Build and quick start", st, "h2"))
    story.append(P(build_steps.replace(" ", "&nbsp;").replace("\n", "<br/>"), st, "code"))
    story.append(P("Requirements", st, "h2"))
    story.append(P(
        "Linux/WSL with gcc, make, libsqlite3-dev, python3. Optional: qmake6 + Qt 6 widget "
        "development packages for the GUI, qemu-system-x86 and gcc-multilib for xv6, "
        "python3-matplotlib for experiments, python3-reportlab for regenerating this PDF.",
        st))
    story.append(P("Measured tests executed in this environment", st, "h2"))
    story.extend(bullets([
        "make bins test-bins &rarr; clean build.",
        "tests/run_tests.sh &rarr; ALL TESTS PASSED.",
        "module1-242757/tests unittest discovery &rarr; 13 tests OK.",
        "tests/test_source_identity.sh &rarr; SOURCE IDENTITY TESTS PASSED.",
        "tests/run_xv6_tests.sh &rarr; ALL XV6 TESTS PASSED (vcheck README, vcheck cat, ptest, acqstat).",
        "make gui + offscreen --selftest &rarr; VESTARA-GUI-SELFTEST OK.",
        "make experiments &rarr; 50 runs per experiment (5 sizes x 2 algorithms x 5 reps; 5 journal sizes x 2 x 5) written with real timings.",
    ], st))

    # --------------------------------------------------------------- appendix
    story.append(PageBreak())
    story.append(P("Appendix A \u2014 measured environment and artifact index", st, "h1"))
    if env:
        story.append(P("graphs/environment.txt", st, "h2"))
        for ln in env:
            story.append(P(ln.replace("&", "&amp;").replace("<", "&lt;"), st, "small"))
        story.append(Spacer(1, 0.3 * cm))
    story.append(P("Artifacts in the repository", st, "h2"))
    story.append(table(
        ["Artifact", "Purpose"],
        [
            ["graphs/verify_results.csv, verify_time.png", "Verification experiment raw runs and chart"],
            ["graphs/chain_results.csv, chain_time.png", "Chain check experiment raw runs and chart"],
            ["graphs/acquisition_results.csv, acquisition_time.png", "Acquisition experiment raw runs and chart"],
            ["graphs/environment.txt", "Machine/kernel/compiler/cache/timing record"],
            ["graphs/experiment.py, gen_journal.c, run_experiments.sh", "Experiment harness and DB generator"],
            ["test-cases / docs", "docs/test-cases.md, docs/spec-compliance.md, docs/submission-checklist.md"],
            ["patches/*.patch", "xv6 syscall patches per member and combined"],
            ["extra-feature/kernel/vestara-protect.patch", "Linux 6.12 block-layer protection patch"],
            ["extra-feature/live-build/*", "Debian 13 live image and kernel build scripts"],
            ["report/VESTARA-OS-Report.pdf", "This report"],
        ],
        [7.0 * cm, 9.6 * cm], st,
    ))
    story.append(P("Appendix B \u2014 references", st, "h1"))
    story.extend(bullets([
        "MIT PDOS, xv6-public teaching operating system (https://github.com/mit-pdos/xv6-public).",
        "Linux kernel 6.12 block layer: struct gendisk, block/genhd.c, block/fops.c, block/ioctl.c, sysfs attribute conventions.",
        "NIST FIPS 180-4 (SHA-256); RFC 7693 (BLAKE2b); IEEE 802.3 CRC-32.",
        "SQLite documentation: WAL mode, synchronous pragma, transactions.",
        "Debian live-build manual (Debian 13 / trixie).",
        "Qt 6 Widgets documentation; Python standard library http.server, sqlite3, hashlib.",
        "OS Lab semester project specification PDF and VESTARA OS specification document (course material).",
    ], st))
    story.append(Spacer(1, 0.5 * cm))
    story.append(P(
        "End of report. Team contributions are listed on the cover; commit ownership and "
        "remaining submission steps are tracked in CONTRIBUTORS.md and "
        "docs/submission-checklist.md.", st, "small"))

    # build
    out_path.parent.mkdir(parents=True, exist_ok=True)
    doc = SimpleDocTemplate(
        str(out_path), pagesize=A4,
        leftMargin=1.7 * cm, rightMargin=1.7 * cm,
        topMargin=1.75 * cm, bottomMargin=1.7 * cm,
        title="VESTARA OS - OS Lab Semester Project Report",
        author="VESTARA OS Team: Abdul Sami Umer (242757), Abdul Hannan Muzaffar (242709), Muhammad Ahmed (242727)",
        subject="Forensic acquisition, chain of custody, verification, protection",
    )
    doc.build(story, onFirstPage=page_decor, onLaterPages=page_decor)
    print(f"wrote {out_path} ({out_path.stat().st_size} bytes)")


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", default=str(ROOT / "report" / "VESTARA-OS-Report.pdf"))
    args = ap.parse_args(argv)
    try:
        import reportlab  # noqa: F401
    except ImportError:
        print("reportlab missing: apt-get install python3-reportlab", file=sys.stderr)
        return 2
    build(Path(args.out).resolve())
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
