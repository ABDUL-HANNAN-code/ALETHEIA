#!/usr/bin/env bash
# Build a Debian kernel package from a Linux 6.12 source tree with the
# VESTARA OS block-layer protection patch applied.
set -euo pipefail

if [ "$#" -lt 1 ]; then
    echo "usage: $0 /path/to/linux-6.12-source-tree" >&2
    exit 2
fi
SRC=$(cd "$1" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
PATCH="$HERE/../kernel/vestara-protect.patch"

cd "$SRC"
if ! grep -q "vestara_protected" include/linux/blkdev.h; then
    patch -p1 < "$PATCH"
fi

if [ -f /boot/config-$(uname -r) ]; then
    cp "/boot/config-$(uname -r)" .config
fi
make olddefconfig
make -j"$(nproc)" deb-pkg
echo "kernel package(s) written to $(dirname "$SRC")/linux-image-*.deb"
