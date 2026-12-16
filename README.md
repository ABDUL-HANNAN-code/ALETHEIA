# ALETHEIA

**A minimal digital-forensics workstation for evidence acquisition, chain of
custody and verification.**

ALETHEIA is a compact Linux toolkit built for a Digital Forensics course
project. It acquires a raw disk image, records a hash-linked chain of custody,
periodically checkpoints that journal, and verifies image digests in parallel.
A local-only web dashboard exposes the case state without any external
dependencies.

The name comes from *aletheia* (ἀλήθεια), the Greek idea of disclosure or
unconcealment — the goal of a forensic examination.

---

## Features

| Area | Implementation |
| :--- | :--- |
| Acquisition | `aletheia acquire` forks `acq_worker`; algorithm **A** is a single-thread read/write loop, algorithm **B** is a reader/writer ring buffer with semaphores and a 1 MiB reader stack |
| Chain of custody | `custodyd` listens on `runtime/custody.fifo`, appends SHA-256 hash-linked events to SQLite, and forks `chain_check` for periodic checkpoints from a detached thread |
| Verification | `verify_worker` runs SHA-256 and BLAKE2b-256 in two 512 KiB-stack threads and joins them; `aletheia verify` compares the result with the acquisition record |
| Reporting | Offline HTML and JSON reports generated directly from the case database |
| Dashboard | `aletheia gui` serves a local-only, CSRF-hardened web UI with acquisition progress, evidence, custody history, timeline, protection and report download |
| Protection (planned) | `protect_ctl` expects `/sys/block/<disk>/aletheia_protected`; the required kernel patch is **not implemented** |
| Teaching kernel (planned) | `xv6/tests/` has example clients; xv6 syscalls are **not implemented** |

---

## Repository layout

```text
src/        C11 core: CLI, acquisition, custody, verification, hashing, DB
gui/        Python stdlib dashboard server + static UI + report generator
tests/      Hash self-test and end-to-end shell test
kernel/     Kernel protection design and outstanding work
xv6/        Example xv6 user programs (kernel work outstanding)
docs/       Architecture, IPC protocol, schema and test notes
```

---

## Build and test (Linux)

Requirements: `gcc`, `make`, `libsqlite3` runtime, Python 3.10+.

```bash
make            # builds into build/
make test       # hash self-test + end-to-end integration test
```

The integration test initialises a case, acquires the same source with both
algorithms, verifies both images, exercises the custody daemon and
checkpoints, generates reports, calls the dashboard API, then tampers with an
image and with the journal to confirm both are detected.

---

## Quick start

```bash
# 1. Create a case
build/aletheia init cases/CASE-2026-001 \
    --case-id CASE-2026-001 --examiner "A. Examiner"

# 2. (Optional) start the custody daemon
build/aletheia daemon cases/CASE-2026-001 --interval 30 &

# 3. Acquire a source (regular files need no protection flag)
build/aletheia acquire cases/CASE-2026-001 /evidence/source.raw \
    --id EV-001 --label "suspect disk" --algo B

# 4. Verify the image
build/aletheia verify cases/CASE-2026-001 EV-001

# 5. Check the journal independently
build/aletheia custody-check cases/CASE-2026-001

# 6. Generate reports
build/aletheia report cases/CASE-2026-001 --format html --out report.html

# 7. Open the dashboard
build/aletheia gui --cases-root cases --port 8484
# http://127.0.0.1:8484
```

For a real block device, protect it first (requires the patched kernel):

```bash
build/aletheia protect /dev/sdb on
build/aletheia acquire cases/CASE-2026-001 /dev/sdb --id EV-001
```

Acquisition refuses an unprotected `/dev/...` source unless
`--allow-unprotected` is given, which exists only for tests.

---

## Design summary

Three cooperating processes match the module split:

1. **`aletheia`** — CLI/orchestrator. Forks and execs workers, forwards
   `SIGINT`/`SIGTERM`, reaps with `waitpid`, records results.
2. **`custodyd`** — listener thread on a FIFO, detached checkpoint thread,
   mutex-protected journal tail and SQLite handle.
3. **`verify_worker` / `acq_worker`** — short-lived workers that report over a
   pipe.

See [`docs/architecture.md`](docs/architecture.md) for the data flow and
[`docs/protocol.md`](docs/protocol.md) for the exact line protocols.

The journal link is:

```text
hash_n = SHA-256(prev_hash | timestamp | actor | event | subject | detail)
```

`prev_hash` of the first entry is 64 zeroes. `chain_check` recomputes every
link and exits 0 (valid), 1 (broken) or 2 (error).

---

## Specification mapping

| Spec item | Where |
| :--- | :--- |
| M1 fork/exec/waitpid | `src/aletheia.c` |
| M2 pipes and FIFOs | `src/aletheia.c`, `src/acq_worker.c`, `src/custodyd.c` |
| M3 signals | `src/aletheia.c`, `src/acq_worker.c`, `src/custodyd.c` |
| M4 threads and stack sizes | `src/acq_worker.c`, `src/custodyd.c`, `src/verify_worker.c` |
| M5 semaphores and mutexes | `src/acq_worker.c`, `src/custodyd.c`, `src/verify_worker.c` |
| M6 algorithms A/B and experiment | `src/acq_worker.c`, `src/verify_worker.c`, `tests/experiment.py` |
| M7 GUI panels | `gui/` |
| SQLite case database | `src/db.c` |
| xv6 syscalls | Outstanding; example clients in `xv6/tests/` |
| Extra: write protection | Outstanding kernel patch; `src/protect_ctl.c` and GUI are interfaces only |

---

## Team

| Member | Registration | Planned module |
| :--- | :--- | :--- |
| Abdul Sami Umer | 242757 | Reporting/dashboard — CSV timeline first |
| Abdul Hannan Muzaffar | 242709 | Chain of custody and case service |
| Muhammad Ahmed | 242727 | Acquisition — source identity first |

These are planned responsibilities, not assertions about commit authorship.
Each member should contribute with their own GitHub identity.
This revised split differs from the original course specification. Confirm
formal role changes with your instructor before submission.

---

## Limitations

* The kernel patch and xv6 syscalls are not implemented. This is a prototype,
  **not a complete live forensic OS**; it has no Debian ISO build.
* The dashboard is single-examiner and local-only; it has no login layer and
  must not be exposed to a network.
* Software write protection is not a substitute for a hardware write blocker.

## License

GPL-3.0-or-later. See [`LICENSE`](LICENSE).
