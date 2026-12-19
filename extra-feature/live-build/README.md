# Building the VESTARA OS extra-feature kernel and Debian 13 live image

Target: Debian 13 (trixie) live system with Linux 6.12 and
`extra-feature/kernel/vestara-protect.patch` applied.

## 1. Build a patched Linux 6.12 kernel package

On a Debian 13 machine with `build-essential bc bison flex libssl-dev
libelf-dev dpkg-dev` installed:

```sh
apt-get source linux
# or: tar xf /usr/src/linux-source-6.12.tar.xz
cd linux-6.12*            # or linux-source-6.12
patch -p1 < /path/to/extra-feature/kernel/vestara-protect.patch
cp /boot/config-$(uname -r) .config   # or use Debian's config in debian/config/amd64
make olddefconfig
make -j"$(nproc)" deb-pkg
```

The generated `../linux-image-6.12*-amd64_*.deb` contains the block-layer
flag and the `vestara_protected` sysfs attribute.  `build-kernel.sh` wraps
this recipe.

## 2. Assemble the live image

```sh
# from a Debian 13 host
./build-live.sh /path/to/linux-image-6.12*-amd64_*.deb
```

`build-live.sh` uses `live-build` (`apt-get install live-build`) with
`--distribution trixie`, installs the patched kernel `.deb` from
`config/packages.chroot/`, adds the package list in
`package-lists/vestara.list.chroot` (Qt6 runtime, python3, SQLite, e2fsprogs,
util-linux, candidate utilities), and runs a chroot hook that installs the
top-level VESTARA binaries and report/dashboard scripts under
`/usr/local/vestara` with wrappers in `/usr/local/bin`.

Build the userspace tree first so the hook can copy the binaries:

```sh
make            # top-level: build/vestara, build/vestara-gui, workers, ...
```

Then boot the ISO in a VM and verify:

```sh
cat /sys/block/<disk>/vestara_protected
sudo ./extra-feature/experiment/protection_test.sh graphs/protection_experiment.csv
```

## 3. Manual integration without rebuilding an ISO (development)

On any Debian 13 VM with the patched kernel installed:

```sh
make
sudo modprobe loop
sudo ./extra-feature/experiment/protection_test.sh graphs/protection_experiment.csv
```

The test script only needs a loop device and will create its own backing
file; it refuses to touch whole disks mounted on the host.
