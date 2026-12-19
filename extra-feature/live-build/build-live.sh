#!/usr/bin/env bash
# Build a Debian 13 (trixie) live ISO carrying the patched VESTARA kernel and
# the userspace binaries.  Run from a Debian 13 host with live-build installed.
set -euo pipefail

if [ "$#" -lt 1 ]; then
    echo "usage: $0 /path/to/linux-image-6.12*-amd64_*.deb" >&2
    exit 2
fi
KDEB=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
HERE=$(cd "$(dirname "$0")" && pwd)
REPO_ROOT=$(cd "$HERE/../.." && pwd)

command -v lb >/dev/null 2>&1 || { echo "live-build (lb) is required" >&2; exit 2; }
if [ ! -x "$REPO_ROOT/build/vestara" ]; then
    echo "build the userspace tree first: (cd $REPO_ROOT && make)" >&2
    exit 2
fi

WORK=$(mktemp -d /tmp/vestara-live-XXXXXX)
trap 'rm -rf "$WORK"' EXIT
cd "$WORK"

lb config \
    --distribution trixie \
    --archive-areas "main contrib non-free-firmware" \
    --linux-flavours none \
    --bootappend-live "boot=live components quiet" \
    --iso-application "VESTARA OS" \
    --iso-publisher "VESTARA OS" \
    --iso-volume "VESTARA OS Live"

mkdir -p config/packages.chroot config/package-lists config/hooks/normal
cp "$KDEB" config/packages.chroot/
cp "$HERE/package-lists/vestara.list.chroot" config/package-lists/

cat > config/hooks/normal/0100-vestara-userspace.hook.chroot <<HOOK
#!/bin/sh
set -e
mkdir -p /usr/local/vestara/bin /usr/local/vestara/src /usr/local/vestara/app
HOOK
# The hook is completed after lb config creates the chroot; copy binaries in
# the binary stage via includes.chroot so no cross-stage path is needed.
mkdir -p config/includes.chroot/usr/local/vestara
cp -a "$REPO_ROOT/build" config/includes.chroot/usr/local/vestara/build
cp -a "$REPO_ROOT/module1-242757" config/includes.chroot/usr/local/vestara/
cp -a "$REPO_ROOT/module2-242709" config/includes.chroot/usr/local/vestara/
cp -a "$REPO_ROOT/module3-242727" config/includes.chroot/usr/local/vestara/
cp -a "$REPO_ROOT/extra-feature" config/includes.chroot/usr/local/vestara/
cp -a "$REPO_ROOT/common" config/includes.chroot/usr/local/vestara/
cp -a "$REPO_ROOT/Makefile" config/includes.chroot/usr/local/vestara/

cat >> config/hooks/normal/0100-vestara-userspace.hook.chroot <<'HOOK'
for b in vestara vestara-gui custodyd chain_check protect_ctl vestara-verify verify_worker acq_worker; do
    if [ -x "/usr/local/vestara/build/$b" ]; then
        ln -sf "/usr/local/vestara/build/$b" "/usr/local/bin/$b"
    fi
done
chmod +x /usr/local/vestara/extra-feature/experiment/protection_test.sh
HOOK

lb build
ISO=$(ls -1 *.iso | head -n1)
cp "$ISO" "$HERE/"
echo "live image: $HERE/$ISO"
