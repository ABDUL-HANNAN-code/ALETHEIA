# Extra feature — session-scoped evidence write protection

## What it is

VESTARA OS adds a **software** write-protection flag to the Linux block layer
(target: Debian 13, kernel 6.12).  An examiner can mark an evidence block
device as protected for the analysis session; while the flag is set the
kernel rejects every write path on the device (and on all of its partitions).

> This is software protection, not a hardware write blocker.  It cannot stop
> a bus-master DMA attack, a device that ignores the flag while mounted by an
> already-running kernel, or physical tampering.  Use a hardware write blocker
> for real evidence whenever one is available.

## Mechanism (`kernel/vestara-protect.patch`)

* `include/linux/blkdev.h` — adds `bool vestara_protected` to `struct gendisk`.
* `block/genhd.c` — exposes `/sys/block/<disk>/vestara_protected`
  (`0644`, root only).  Writing `1` protects the disk and all partitions;
  writing `0` clears protection.  Reading returns `0` or `1`.  Each change is
  logged with `pr_info("vestara: write protection ...")`.
* `block/fops.c` —
  * `blkdev_open()` returns `-EROFS` for a write open
    (`BLK_OPEN_WRITE` / `BLK_OPEN_WRITE_IOCTL`) on a protected disk.  This
    stops `dd of=...`, `mkfs.*`, `blkdiscard` and `protect_ctl`-style write
    opens before any I/O is submitted.
  * `blkdev_write_iter()` returns `-EROFS` for writes to an already-open
    file descriptor (protection switched on after the descriptor was opened).
  * `blkdev_fallocate()` returns `-EROFS`, rejecting zero-range and
    punch-hole mutations (`BLKZEROOUT` / discard fallbacks).
* `block/ioctl.c` — `BLKDISCARD`, `BLKSECDISCARD`, `BLKZEROOUT` and the zone
  management ioctls (`BLKRESETZONE`, `BLKOPENZONE`, `BLKCLOSEZONE`,
  `BLKFINISHZONE`) return `-EROFS` on a protected disk.

Reads, `BLKGETSIZE64`, `BLKGETDISKSEQ`, SMART/passthrough may still be open;
the patch does not attempt to filter every driver-specific ioctl.  Acquisition
(`module3`) additionally polls the flag through the sysfs attribute before it
starts.

The patch applies to upstream Linux **v6.12**:

```sh
git apply --check extra-feature/kernel/vestara-protect.patch
```

## Member responsibilities

| Member | Part |
|--------|------|
| Member 1 (242757) | Shows the protection state on the dashboard and records it in the report and custody audit timeline (`vestara status`, `report.py`, `dashboard/server.py`, Qt overview/verification panes). |
| Member 2 (242709) | Owns the kernel patch, the sysfs attribute and `protect_ctl` (`module2-242709/tools/protect_ctl.c`). |
| Member 3 (242727) | Reads the sysfs flag before acquisition and fails closed: a block-device source is refused unless `vestara_protected == 1` (only `--allow-unprotected` overrides this, for development testing). |

## User-space control: `protect_ctl` / `vestara protect`

`protect_ctl` (built by the top-level `make`) resolves a device or partition
to `/sys/block/<disk>/vestara_protected`, reads or writes `0`/`1`, records a
`protection` row in the case database and appends a custody audit event:

```sh
sudo ./build/protect_ctl /dev/sdb on           # protect whole disk
sudo ./build/protect_ctl /dev/sdb1 status       # prints state, exit 0 protected / 3 unprotected
sudo ./build/protect_ctl --case cases/CASE-1 /dev/sdb off
```

`vestara protect [--case CASE_DIR] DEVICE on|off|status` wraps the same
binary.  The Qt **Acquisition** tab has a Protect / Unprotect toggle and
shows `protection: protected` or `protection: unprotected`.  On an ordinary
kernel without the patch the sysfs file is absent: `protect_ctl` reports
`unsupported` and `vestara acquire` refuses a `/dev/...` block source unless
`--allow-unprotected` is given.  Regular-file sources are allowed for lab
exercises and are labelled `protection=regular-file`.

## Experiment (`experiment/protection_test.sh`)

`x`: write attempt type — `write`, `dd`, `mkfs`, `discard`;
`y`: blocked or permitted, for a protected vs unprotected loop/block device.

The script creates a scratch loop device backed by a temporary file (it
refuses to touch `/dev/sd*`, mounted or root devices unless
`VESTARA_TEST_DEV` explicitly names a spare block device), runs the four
attempts with the flag cleared and with the flag set, and writes
`graphs/protection_experiment.csv` (or the path given as argument):

```sh
sudo ./extra-feature/experiment/protection_test.sh graphs/protection_experiment.csv
```

It requires the patched kernel (sysfs file present), `losetup`, `dd`,
`mkfs.ext4` (e2fsprogs) and python3.  The separate C helper sources
`attempt_write.c` and `attempt_discard.c` can be compiled with `make` in the
experiment directory if python3 is unavailable in the live image.

## Building the Debian 13 live kernel

See `live-build/README.md` and `live-build/build-kernel.sh`.  In short:
apply `kernel/vestara-protect.patch` to the Debian 13 `linux-source-6.12`
tree, build `linux-image-*.deb`, include it in the live-build package list
(or install it in a live-build hook), then rebuild the ISO.  `protect_ctl`
and the VESTARA binaries are installed under `/usr/local/bin` and the top-level
`app/vestara.pro` GUI is installed under `/usr/local/bin/vestara-gui`.

## Validation status in this repository

* Patch generated and `git apply --check` verified against upstream Linux
  **v6.12** source files (`block/fops.c`, `block/genhd.c`, `block/ioctl.c`,
  `include/linux/blkdev.h`).
* The full live boot / loop-device protection matrix must be run on a
  machine booted with the patched 6.12 kernel; `protection_test.sh` produces
  the measured CSV (no results are fabricated here).
