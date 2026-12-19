# Specification compliance matrix

This document maps every requirement from the OS Lab semester project PDF
and the VESTARA OS specification document to its implementation and test
evidence. Status meanings:

* **Done + tested** — implemented and exercised by the automated suites.
* **Implemented; target validation pending** — code/config is present and
  syntax/apply checked, but needs the real Debian 13 / patched kernel / group
  numbering environment to complete.
* **Team process action** — cannot be done by a single integration commit
  (other members' own commits, repo rename/push, tag, zip, submission).

## 1. Repository layout, naming and hygiene

| Requirement | Where | Status |
| :--- | :--- | :--- |
| `README.md` at repository root | `README.md` (build/run/overview/layout/limitations) | Done |
| `CMakeLists.txt` **or** `Makefile` | `Makefile` (root) builds all binaries, GUI, tests, experiments | Done + tested |
| `app/` shared Qt main window + `.pro` | `app/mainwindow.*`, `app/verificationtab.*`, `app/custodytab.*`, `app/acquisitiontab.*`, `app/vestara.pro` | Done + tested (`--selftest`) |
| `module1-<Reg-ID>/` | `module1-242757/` (src, report, dashboard, tests) | Done + tested |
| `module2-<Reg-ID>/` | `module2-242709/` (src, tools, tests) | Done + tested |
| `module3-<Reg-ID>/` | `module3-242727/` (src, tests) | Done + tested |
| `extra-feature/` | `extra-feature/{README.md,kernel/,experiment/,live-build/}` | Done; live matrix pending |
| `xv6/` shared source tree | `xv6/` = unmodified `mit-pdos/xv6-public` + add-on (see `xv6/README.md`) | Done + tested in QEMU |
| `patches/` with `member1.patch`, `member2.patch`, `member3.patch`, `combined.patch` | `patches/` | Done + apply-checked |
| `graphs/` experiment data/images | `graphs/` CSVs, `environment.txt`, PNG charts, harness | Done (real data) |
| `report/` final report PDF | `report/VESTARA-OS-Report.pdf` + `report/README.md` | Done |
| `.gitignore` includes `build/`, `*.o`, `*.d`, `*.img`, `*.sym`, `*.asm`, `fs.img`, `xv6.img`, `*.pro.user`, `moc_*`, `ui_*` | `.gitignore` (asserted by `tests/run_tests.sh`) | Done + tested |
| Repository name `CS325L-A-<group no>-VESTARA` | Local folder is `CS325L-A-VESTARA`; GitHub repo rename + folder/group number | **Team process action** (group number unknown) |
| Program naming VESTARA everywhere (binaries, FIFOs, sysfs, DB env, web header) | `vestara`, `vestara-verify`, `verify_worker`, `custodyd`, `chain_check`, `acq_worker`, `protect_ctl`, `vestara-gui`; `evidence.fifo`, `custody.fifo`; `vestara_protected`; `VESTARA_BIN`; `X-Vestara` | Done |
| Target system Debian 13 live + "web dashboard" | Live-build scripts `extra-feature/live-build/`; Qt app `app/` **and** local-only web dashboard `module1-242757/dashboard/` | Scripts done; live ISO build pending target host |

## 2. Team and module split

| Member | Reg. | Module | Implementation |
| :--- | :--- | :--- | :--- |
| Abdul Sami Umer | 242757 | Verification, reports, dashboard | `module1-242757/`, `app/verificationtab.*`, xv6 `fcrc`/`vcheck` |
| Abdul Hannan Muzaffar | 242709 | Chain of custody and case service | `module2-242709/`, `app/custodytab.*`, xv6 `protect`/`ptest`, `extra-feature/kernel/` |
| Muhammad Ahmed | 242727 | Evidence acquisition | `module3-242727/`, `app/acquisitiontab.*`, xv6 `diskreads`/`acqstat`, `graphs/` |

Commit ownership requirements are in `CONTRIBUTORS.md` and `handoffs/`.
Members 1 and 2 must still commit their own module folders from their own
accounts (**Team process action**); authorship/dates must not be fabricated.

## 3. Module 1 — processes, IPC, signals, threads, sync, algorithms

| Requirement | Implementation | Status |
| :--- | :--- | :--- |
| `vestara-verify` forks/execs `verify_worker`, one per image, and waits (`waitpid`) | `module1-242757/src/vestara_verify.c` `run_verify_worker()` | Done + tested |
| Pipe **P2** `verify_worker → vestara-verify` | `pipe()` in `run_verify_worker`, `RESULT|OK|<sha256>|<blake2b-256>|<bytes>` / `RESULT|FAIL||||<error>`, read by service | Done + tested |
| FIFO `evidence.fifo` `vestara → vestara-verify` with `EVIDENCE|<case-dir>|<case-id>|<id>|<image>|<size>|<sha256>|<status>` | `common/protocol.c`, `vestara.c`, `vestara_verify.c` (`runtime/evidence.fifo`) | Done + tested |
| SHA-256 and BLAKE2b-256 computed in two separate threads | `verify_worker.c` `sha_thread` and `blake_thread` (algorithm B); sequential in algorithm A | Done + tested against Python `hashlib` |
| Threads use 512 KB stacks, joined | `pthread_attr_setstacksize(&attr, 512*1024)`, `pthread_join` | Done (source) + tested by run |
| `sem_done` + mutex on shared result | `sem_t done` posted per hash thread; `pthread_mutex_t lock` guards result/bytes/errors; main waits `sem_wait(&v.done)` | Done |
| SIGINT/SIGTERM forwarded to worker; result saved as operational failure (`status=failed`, `VERIFICATION_FAILED`, `operational failure: interrupted...`), never tamper | `vestara_verify.c` `on_signal`, `g_stop` branch; tested with slow 256 MiB image and SIGTERM to service | Done + tested |
| SIGPIPE ignored/logged | `signal(SIGPIPE, SIG_IGN)`, FIFO errors logged | Done |
| Algorithm A sequential vs B parallel two threads, experiment verification time vs image MB | `verify_worker --algo A|B`, `graphs/experiment.py` section 1, `graphs/verify_time.png` | Done + measured |
| GUI overview, match/mismatch, timeline, report download | `app/verificationtab.cpp`, `app/mainwindow.cpp`; web dashboard `/api/case`, `/api/report` | Done (GUI selftest; API tested) |
| Protection state in dashboard, report and audit timeline (extra feature role) | Dashboard returns `protection` rows; report has "Evidence protection state" table; `PROTECTION_*` events appear in timeline | Done + tested |
| Offline reports | `module1-242757/report/report.py` via `vestara report --format json|html` | Done + tested |
| xv6 `fcrc(path, &crc)` kernel CRC32 via `readi()`/`copyout()`, test `vcheck` | `xv6/fcrc.c`, `xv6/vcheck.c`; QEMU `vcheck README` and `vcheck cat` print `vcheck: PASS` | Done + tested |

## 4. Module 2 — case service, custody, protection control, xv6

| Requirement | Implementation | Status |
| :--- | :--- | :--- |
| SQLite case DB (cases, evidence, custody, checkpoints, protection) | `module2-242709/src/db.c/.h`; WAL + `synchronous=FULL` | Done + tested |
| FIFO `custody.fifo` events from `vestara`, `vestara-verify`, `protect_ctl` to `custodyd` | `runtime/custody.fifo`, `EVENT|<actor>|<event>|<subject>|<detail>` | Done + tested |
| `custodyd` listener thread + detached checkpoint thread with 256 KB stack | `listener_thread` default stack; `pthread_attr_setstacksize(256*1024)` + `PTHREAD_CREATE_DETACHED` for `checkpoint_thread` | Done |
| `custodyd` forks/execs `chain_check` one per checkpoint and waits | `do_checkpoint()` fork/exec + `waitpid`; captures pipe **P3** | Done + tested |
| Pipe **P3** `chain_check → custodyd` | pipe in `do_checkpoint()`, `chain_check --json` read by daemon | Done + tested |
| `sem_pending` + journal/SQLite mutex | `sem_t g_pending`, `g_qspace`; `g_q_lock` for queue, `g_db_lock` for DB/journal tail | Done |
| `custodyd` SIGTERM drains queue + commits final checkpoint | `on_signal` sets `g_stop`; listener drains, main commits queue, `do_checkpoint()` final; logs `final checkpoint written; shutting down` | Done + tested |
| `custodyd` SIGUSR1 logs journal entries/tail | handler sets flag; main logs `SIGUSR1: journal entries=... tail=...` | Done + tested |
| SIGPIPE ignored/logged; SIGCHLD/waitpid reaping | `signal(SIGPIPE, SIG_IGN)`; `waitpid` loop in `do_checkpoint` | Done |
| Chain algorithms: A SHA-256 link, B BLAKE2b-256 link | `db_chain_hash()`, `db_append_event()`, `chain_check --algo A|B`; case `chain_algo` from `vestara init --chain-algo` | Done + tested (valid/broken/tampered) |
| Experiment chain verify ms vs entries | `graphs/gen_journal.c` + `chain_check`, `graphs/chain_time.png` | Done + measured |
| Terminate custodyd during journal write → final checkpoint + chain valid after restart | `tests/run_tests.sh` section | Done + tested |
| GUI case list, custody history, chain valid/broken, last checkpoint time+result | `app/custodytab.cpp`; dashboard `/api/case` returns custody, chain, checkpoints | Done (GUI selftest; API tested) |
| `protect_ctl` + sysfs + kernel patch (extra feature) | `module2-242709/tools/protect_ctl.c`; `extra-feature/kernel/vestara-protect.patch` (`/sys/block/<disk>/vestara_protected`, `struct gendisk` flag, guards in `block/genhd.c`, `block/fops.c`, `block/ioctl.c`) | Implemented; patch apply-checked on Linux 6.12; live build pending |
| xv6 `protect(path)` inode table; `write`, `open(O_TRUNC)`, `unlink` return -1; test `ptest` | `xv6/protect.c`, `xv6/sysfile.c`, `xv6/ptest.c`; QEMU `ptest: PASS` | Done + tested |

## 5. Module 3 — acquisition, identity, CLI, xv6

| Requirement | Implementation | Status |
| :--- | :--- | :--- |
| CLI forks/execs one `acq_worker` per source and waits | `vestara.c` `cmd_acquire()` fork/exec + `waitpid`; SIGCHLD handler | Done + tested |
| Pipe **P1** `acq_worker → vestara` (progress/result) | `pipe(p1)`, worker inherits fd 3; `PROGRESS|<bytes>|<total>`, `RESULT|OK|...`/`PARTIAL`/`FAIL` | Done + tested |
| Acquisition A single-thread loop vs B reader (1 MB stack) + writer connected by ring buffer | `acq_worker.c`: `run_single()`; B `reader_thread` with `pthread_attr_setstacksize(1*1024*1024)`, 4×1 MiB ring, writer thread | Done + tested (images identical) |
| `sem_empty`/`sem_full` + ring mutex | `sem_init(&sem_empty, 0, nslots)`, `sem_init(&sem_full, 0, 0)`, `pthread_mutex_t lock` guards head/tail/counters/errors | Done |
| Experiment acquisition time vs source MB | `graphs/experiment.py` section 3, `graphs/acquisition_time.png` | Done + measured |
| SIGINT/SIGTERM handling; forwards to worker; worker flushes/closes/renames to `.partial` | `vestara.c` `forward_signal` → SIGTERM to worker; `acq_worker.c` renames dest to `<dest>.partial`, emits `RESULT|PARTIAL`; CLI records `status=partial`, `ACQUISITION_PARTIAL` | Done + tested (CLI SIGINT + worker SIGTERM) |
| Source identity + destination collision checks | `module3-242727/src/identity.c/.h`; canonical realpath, inode comparison, symlink/hardlink refusal, unsupported type rejection | Done + tested (`tests/test_source_identity.sh`) |
| Reads `/sys/block/<disk>/vestara_protected` before acquisition; fails closed if unprotected | `identity.c` `protection_required()`; `vestara.c` refuses before open unless `--allow-unprotected` (tests only) | Done; refusal tested on unpatched kernel; protected pass-through pending patched kernel |
| GUI source identity + destination, progress bar + bytes, status complete/failed/partial | `app/acquisitiontab.cpp` (identity, destination, progress bar, bytes, status, history) | Done (GUI selftest) |
| xv6 `diskreads()` counting cache misses under bcache lock, test `acqstat` | `xv6/bio.c` increments under `bcache.lock` on `bread()` miss; `xv6/diskreads.c`, `xv6/acqstat.c`; QEMU `acqstat: PASS` | Done + tested |
| `vestara` CLI subcommands | `init`, `acquire`, `verify`, `verify-service`, `daemon`, `custody-check`, `status`, `report`, `protect`, `dashboard`, `gui` | Done + tested |

## 6. Extra feature — session-scoped evidence write protection

| Requirement | Implementation | Status |
| :--- | :--- | :--- |
| Linux block-layer protection flag + RW sysfs `/sys/block/<disk>/vestara_protected` | `extra-feature/kernel/vestara-protect.patch` (Linux 6.12: `include/linux/blkdev.h`, `block/genhd.c`, `block/fops.c`, `block/ioctl.c`) | Implemented; `git apply --check` passed on Linux 6.12; not built/booted here |
| Protect / Unprotect from GUI | `app/custodytab.cpp` Protect/Unprotect buttons (and acquisition tab protection toggle); dashboard `/api/protect` | Done (selftest; API endpoint) |
| Write-attempt experiment: write, dd, mkfs, discard × protected/unprotected | `extra-feature/experiment/protection_test.sh`, `attempt_write.c`, `attempt_discard.c` → CSV; plotted by `graphs/experiment.py --only-protection` | Scripts/helpers validated; **matrix not run** without patched kernel |
| Acquisition fails closed if unprotected | `vestara.c` + `identity.c` block-device check before open | Done; refusal tested, protected-path test pending patched kernel |
| Debian 13 live-system packaging scripts | `extra-feature/live-build/build-kernel.sh`, `build-live.sh`, `package-lists/vestara.list.chroot`, README | Scripts syntax-checked; live image build pending target host |

## 7. Required key test cases

See `docs/test-cases.md` for exact commands, assertions and evidence.

| Test case | Status |
| :--- | :--- |
| Unchanged verification → MATCH + audit event | Passed |
| Truncate then verify → MISMATCH / not accepted | Passed |
| `dd`/write to protected device → rejected + sysfs protected | Pending patched kernel (script ready) |
| SIGTERM to `custodyd` during journal write → final checkpoint + valid chain after restart | Passed |
| Acquire to valid destination → image + identity/metadata recorded | Passed |
| Ctrl+C during acquisition → `.partial`, never complete | Passed |

## 8. Git, submission and process rules

| Rule | Status |
| :--- | :--- |
| Each member commits own module from own account | Muhammad Ahmed (242727) commits integration/module 3; **Members 1 and 2 must commit their module folders from their accounts** (handoff commands provided); earlier history by Abdul Hannan Muzaffar |
| Small commits across Week 9–14 | This integration is split into small logical commits; do not back-date |
| No fabricated authors/dates | Followed; no other member's author identity is forged |
| No force-push / history rewrite / repo deletion | Followed (no push done) |
| Tag `final-submission` | Pending after all members' commits and repo rename |
| Zip includes `.git` | Pending (`zip -r ... .git`) |
| Submit commit hash + repo link + report PDF | Pending user |

See [`docs/submission-checklist.md`](submission-checklist.md) for the exact
remaining commands.
