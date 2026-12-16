#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# End-to-end test: acquisition (A and B), verification, custody daemon,
# checkpoints, tamper detection, reporting and the dashboard API.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BIN="$ROOT/build"
export PATH="$BIN:$PATH"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

pass() { printf 'ok   %s\n' "$1"; }
fail() { printf 'FAIL %s\n' "$1" >&2; exit 1; }

echo "== hashes =="
"$BIN/hash_test"

echo "== case init =="
CASE="$TMP/CASE-2026-001"
"$BIN/aletheia" init "$CASE" --case-id CASE-2026-001 --examiner "Test Examiner" >/dev/null
[ -f "$CASE/case.db" ] || fail "case.db not created"
pass "case initialized"
if "$BIN/aletheia" init "$CASE" --case-id DIFFERENT --examiner "Other" >"$TMP/reinit.out" 2>&1; then
  fail "case directory accepted a different case ID"
fi
grep -q 'already belongs to CASE-2026-001' "$TMP/reinit.out" ||
  fail "conflicting case ID did not give a clear error"
CASE_COUNT="$(python3 - "$CASE/case.db" <<'PY'
import sqlite3, sys
with sqlite3.connect(sys.argv[1]) as db:
    print(db.execute("SELECT COUNT(*) FROM cases").fetchone()[0])
PY
)"
[ "$CASE_COUNT" -eq 1 ] || fail "conflicting init added a second case"
pass "conflicting case ID rejected"

echo "== acquisition =="
head -c 4194304 /dev/urandom > "$TMP/source.raw"
"$BIN/aletheia" acquire "$CASE" "$TMP/source.raw" --id EV-A --label "algo A" --algo A >/dev/null
"$BIN/aletheia" acquire "$CASE" "$TMP/source.raw" --id EV-B --label "algo B" --algo B >/dev/null
[ -f "$CASE/evidence/EV-A.raw" ] || fail "algo A image missing"
[ -f "$CASE/evidence/EV-B.raw" ] || fail "algo B image missing"
cmp -s "$TMP/source.raw" "$CASE/evidence/EV-A.raw" || fail "algo A image differs"
cmp -s "$TMP/source.raw" "$CASE/evidence/EV-B.raw" || fail "algo B image differs"
pass "both algorithms produced identical images"

echo "== verification =="
"$BIN/aletheia" verify "$CASE" EV-A >/dev/null || fail "EV-A did not verify"
"$BIN/aletheia" verify "$CASE" EV-B >/dev/null || fail "EV-B did not verify"
pass "digests match"

echo "== custody chain =="
OUT="$("$BIN/chain_check" --db "$CASE/case.db" --case CASE-2026-001)"
[[ "$OUT" == CHAIN\|valid\|* ]] || fail "chain not valid: $OUT"
pass "chain valid before daemon"

echo "== custody daemon =="
"$BIN/aletheia" daemon "$CASE" --interval 1 >/dev/null 2>&1 &
DPID=$!
sleep 0.6
[ -p "$CASE/runtime/custody.fifo" ] || fail "custody fifo missing"
printf 'EVENT|tester|NOTE|EV-A|daemon round-trip\n' > "$CASE/runtime/custody.fifo"
sleep 1.2
kill -USR1 "$DPID" 2>/dev/null || true
sleep 0.3
kill -TERM "$DPID"
wait "$DPID" || true
OUT="$("$BIN/chain_check" --db "$CASE/case.db" --case CASE-2026-001)"
[[ "$OUT" == CHAIN\|valid\|* ]] || fail "chain invalid after daemon: $OUT"
COUNT="$(python3 - "$CASE/case.db" <<'PY'
import sqlite3, sys
c = sqlite3.connect(sys.argv[1])
print(c.execute("SELECT COUNT(*) FROM checkpoints").fetchone()[0])
c.close()
PY
)"
[ "$COUNT" -ge 1 ] || fail "no checkpoint written"
pass "daemon appended event and wrote a checkpoint"

echo "== reports =="
"$BIN/aletheia" report "$CASE" --format json --out "$TMP/report.json" >/dev/null
"$BIN/aletheia" report "$CASE" --format html --out "$TMP/report.html" >/dev/null
[ -s "$TMP/report.json" ] || fail "json report empty"
grep -q 'CASE-2026-001' "$TMP/report.html" || fail "html report missing case id"
python3 - "$TMP/report.json" <<'PY'
import json, sys
data = json.load(open(sys.argv[1]))
assert data["chain"]["valid"] is True, "report chain not valid"
assert len(data["evidence"]) == 2, "expected two evidence items"
print("ok   report content")
PY

echo "== dashboard API =="
python3 "$ROOT/gui/server.py" --cases-root "$TMP" --port 18505 >"$TMP/server.log" 2>&1 &
SPID=$!
sleep 1
python3 - <<'PY'
import json, urllib.request
def get(path):
    with urllib.request.urlopen("http://127.0.0.1:18505" + path) as r:
        return json.load(r)
cases = get("/api/cases")
assert cases["ok"] and len(cases["cases"]) == 1, cases
data = get("/api/case?case=CASE-2026-001")["data"]
assert data["chain"]["valid"] is True
assert len(data["evidence"]) == 2
assert data["case"]["case_id"] == "CASE-2026-001"
print("ok   dashboard API")
PY
kill -TERM "$SPID" 2>/dev/null || true
wait "$SPID" 2>/dev/null || true

echo "== tamper detection =="
printf 'X' | dd of="$CASE/evidence/EV-A.raw" bs=1 seek=128 conv=notrunc status=none
if "$BIN/aletheia" verify "$CASE" EV-A >/dev/null 2>&1; then
  fail "tampered image still verified"
fi
pass "modified image reported as mismatch"

python3 - "$CASE/case.db" <<'PY'
import sqlite3, sys
c = sqlite3.connect(sys.argv[1])
c.execute("UPDATE custody SET detail='tampered' WHERE seq=2")
c.commit()
c.close()
PY
if "$BIN/chain_check" --db "$CASE/case.db" --case CASE-2026-001 >/dev/null 2>&1; then
  fail "tampered journal still valid"
fi
pass "modified journal reported as broken"

echo
echo "ALL TESTS PASSED"
