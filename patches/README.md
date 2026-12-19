# xv6 syscall patches

All four patches use the repository-relative prefix `a/xv6/...` / `b/xv6/...`
and are standard unified `git diff` output for the shared xv6 teaching
kernel add-on.

| Patch | Contents | Owner |
| :--- | :--- | :--- |
| `member1.patch` | `fcrc` syscall: `fcrc.c`, `vcheck.c`, syscall registration, `Makefile` | Abdul Sami Umer (242757) |
| `member2.patch` | `protect` syscall: `protect.c`, `ptest.c`, `sysfile.c`/`fs.c`/`fcntl.h` hooks, syscall registration, `Makefile` | Abdul Hannan Muzaffar (242709) |
| `member3.patch` | `diskreads` syscall: `bio.c` cache-miss counter, `diskreads.c`, `acqstat.c`, syscall registration, `Makefile` | Muhammad Ahmed (242727) |
| `combined.patch` | All three syscalls plus `xv6/README.md` and the shared `Makefile` warning/flag adjustments | shared integration |

Because the syscall registration table, `syscall.h`, `user.h`, `usys.S` and
`Makefile` are shared files, each member patch includes the hunks needed to
apply **to a pristine xv6 tree on its own**. They are not meant to be
stacked on top of each other sequentially; use `combined.patch` for the full
add-on.

## Apply from this repository root

```sh
git apply patches/combined.patch        # adds the full add-on to xv6/
```

`patches/combined.patch` is verified against the integrated `xv6/` tree with
`git apply -R --check patches/combined.patch` (also asserted by
`tests/run_tests.sh`).

## Apply a member patch to a clean xv6 source directory

```sh
# inside a pristine mit-pdos/xv6-public checkout, with the patch outside:
patch -p2 < /path/to/patches/member1.patch
make && make fs.img
# boot QEMU and run: vcheck README   (expects "vcheck: PASS")
```

`-p2` strips `a/xv6/` so files land directly in the xv6 root. Equivalently,
from a directory containing the xv6 folder as `xv6/`:

```sh
git apply patches/member2.patch
```

## Verification performed here

* Each member patch was applied to a clean copy of `mit-pdos/xv6-public`,
  built with `make` + `make fs.img`, booted in QEMU, and its test program
  passed: `vcheck README` / `vcheck cat`, `ptest`, `acqstat`.
* `combined.patch` corresponds exactly to the integrated `xv6/` tree and
  reverse-applies cleanly; `make xv6-test` runs all four QEMU checks and
  prints `ALL XV6 TESTS PASSED`.

## Rebuilding the patches

After changing files in `xv6/`, regenerate the combined patch from a clean
pristine tree, for example:

```sh
git diff --no-index --src-prefix=a/ --dst-prefix=b/ /path/to/pristine/xv6 xv6 \
  | sed 's#/path/to/pristine/xv6#a/xv6#g; s#xv6/#b/xv6/#g' > patches/combined.patch
```

Then verify `git apply -R --check patches/combined.patch` succeeds from the
repository root. Note the repository root is not a git clean tree during
this integration work, so the reverse-check is the authoritative test.
