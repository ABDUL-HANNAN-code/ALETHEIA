# Handoff — Abdul Hannan Muzaffar (242709, Member 2)

## Your module

| Area | Files |
| :--- | :--- |
| Case database | `module2-242709/src/db.c`, `db.h` |
| Custody daemon | `module2-242709/src/custodyd.c` |
| Chain checker | `module2-242709/src/chain_check.c` |
| Protection control | `module2-242709/tools/protect_ctl.c` |
| GUI custody/protection tab | `app/custodytab.cpp/.h` (shared Qt app) |
| xv6 syscall | `xv6/protect.c`, `xv6/ptest.c`, hooks in `xv6/sysfile.c`/`fs.c` (patch: `patches/member2.patch`) |
| Kernel protection patch | `extra-feature/kernel/vestara-protect.patch`, `extra-feature/live-build/`, `extra-feature/experiment/` |

Implemented requirements: SQLite WAL/synchronous=FULL schema
(`cases`, `evidence`, `custody`, `checkpoints`, `protection`); `custody.fifo`
events from `vestara`/`vestara-verify`/`protect_ctl`; listener thread +
detached 256 KiB checkpoint thread; `chain_check` fork/exec + waitpid with
pipe P3; `sem_pending`/`sem_qspace` + queue/database mutexes; SIGTERM drains
queue and writes final checkpoint; SIGUSR1 logs journal tail/entries; SIGPIPE
ignored; SHA-256 (A) vs BLAKE2b-256 (B) chain links; `protect_ctl` sysfs
`/sys/block/<disk>/vestara_protected` + DB + audit events; Linux 6.12
block-layer patch.

## What to do from your account

1. Configure git with **your own** name/email (do not use Muhammad Ahmed's
   identity and do not change dates):

   ```sh
   git config user.name "Abdul Hannan Muzaffar"
   git config user.email "<your GitHub email>"
   git pull            # after the integrator pushes the integration commits
   ```

2. Verify the build and tests:

   ```sh
   make bins test-bins
   bash tests/run_tests.sh
   make xv6-test
   ```

3. Review `module2-242709/`, the kernel patch and protection pieces; make
   small meaningful commits from your account, for example:
   * add dedicated tests for `chain_check` / DB behaviour in
     `module2-242709/tests/` (e.g. empty journal, broken link at first
     entry, BLAKE2b vs SHA-256 mismatch);
   * document your local test run or live-kernel results in
     `module2-242709/README.md` / `extra-feature/README.md`;
   * commit the GUI custody/protection tab files you reviewed/changed
     (`app/custodytab.cpp`, `app/custodytab.h`) — touch only your tab.

   ```sh
   git add module2-242709 app/custodytab.cpp app/custodytab.h
   git commit -m "module2: add chain edge-case tests and review notes"
   git push origin main
   ```

   (Normal push only; never force-push or rewrite history.)

4. **Target-kernel validation (important for the extra feature):** the
   Linux 6.12 patch was `git apply --check` verified and the scripts were
   syntax/compile checked, but the kernel was **not built or booted** in the
   development environment. On a Debian 13 machine with `live-build` and
   kernel build dependencies, build the patched kernel/live image
   (`extra-feature/live-build/README.md`), boot it, and run:

   ```sh
   sudo ./extra-feature/experiment/protection_test.sh graphs/protection_experiment.csv
   python3 graphs/experiment.py --only-protection
   ```

   Commit the resulting `graphs/protection_experiment.csv` and
   `graphs/protection_matrix.png` from your account with a note of the
   kernel version and machine. If you cannot boot it, keep the honest
   "not run" note in the READMEs/report.

5. If you change `common/`, `xv6/` shared files or `Makefile`, coordinate
   with the other members first.

## Checks already passing here

* `custodyd` FIFO event round-trip, SIGUSR1, checkpoints pass.
* SIGTERM mid-journal-write produced a final valid checkpoint (entries match
  total count) and chain stayed valid after daemon restart.
* Tampered DB copy → `CHAIN|broken|2|...` exit 1.
* `protect_ctl` reports `unsupported` (exit 1) on this unpatched kernel; an
  unprotected block device is refused by acquisition before opening.
* xv6 QEMU: `ptest` prints `ptest: PASS`.
* `patches/member2.patch` applied to pristine xv6 and passed QEMU earlier.

Questions to confirm with the group: final group number for the repo name
`CS325L-A-<Gxx>-VESTARA`, and tag `final-submission` after all members commit.
