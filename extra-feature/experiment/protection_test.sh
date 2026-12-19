#!/usr/bin/env bash
# VESTARA OS extra-feature experiment: session-scoped evidence write protection.
#
# Runs four write attempts (write, dd, mkfs, discard) against a scratch loop
# device with the kernel flag cleared and set, and records blocked/permitted.
# Requires the patched 6.12 kernel (sysfs attribute present), root, losetup,
# dd, mkfs.ext4 and python3.
set -u

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
REPO_ROOT=$(cd "$SCRIPT_DIR/../.." && pwd)
OUT=${1:-"$REPO_ROOT/graphs/protection_experiment.csv"}
LOOPDEV=${VESTARA_TEST_DEV:-}
BACKING=""

cleanup() {
    if [ -n "$BACKING" ] && [ -n "$LOOPDEV" ] && [ -z "${VESTARA_TEST_DEV:-}" ]; then
        losetup -d "$LOOPDEV" 2>/dev/null || true
    fi
    if [ -n "$BACKING" ]; then
        rm -f "$BACKING"
    fi
}
trap cleanup EXIT

if [ "$(id -u)" -ne 0 ]; then
    echo "protection_test: must run as root to write sysfs and use loop devices" >&2
    exit 2
fi

if [ -z "$LOOPDEV" ]; then
    command -v losetup >/dev/null 2>&1 || { echo "protection_test: losetup not found" >&2; exit 2; }
    BACKING=$(mktemp /tmp/vestara-protect-XXXXXX.img)
    truncate -s 64M "$BACKING"
    LOOPDEV=$(losetup --find --show "$BACKING" 2>/dev/null) || {
        echo "protection_test: could not attach a loop device" >&2; exit 2; }
else
    case "$LOOPDEV" in
        /dev/sd*|/dev/nvme*|/dev/vd*|/dev/hd*)
            echo "protection_test: refusing to test whole disk $LOOPDEV; use a scratch loop/spare device" >&2
            exit 2
            ;;
    esac
    if findmnt -n -o TARGET --source "$LOOPDEV" >/dev/null 2>&1 || mount | grep -q " $LOOPDEV "; then
        echo "protection_test: refusing to test mounted device $LOOPDEV" >&2
        exit 2
    fi
fi

DEVNAME=$(basename "$(readlink -f "$LOOPDEV")")
ATTR="/sys/block/$DEVNAME/vestara_protected"
if [ ! -e "$ATTR" ]; then
    echo "protection_test: $ATTR missing; boot the patched VESTARA kernel first" >&2
    exit 2
fi

DEV_SIZE=$(blockdev --getsize64 "$LOOPDEV" 2>/dev/null || echo 67108864)

write_attempt() {
    python3 - "$LOOPDEV" <<'PY'
import errno, os, sys
dev = sys.argv[1]
try:
    fd = os.open(dev, os.O_WRONLY)
    try:
        os.write(fd, b"\0" * 512)
        os.fsync(fd)
    finally:
        os.close(fd)
except OSError as e:
    print("write error:", e, file=sys.stderr)
    sys.exit(1)
sys.exit(0)
PY
}

dd_attempt() {
    dd if=/dev/zero of="$LOOPDEV" bs=512 count=1 conv=notrunc,fsync status=none 2>&1
}

mkfs_attempt() {
    if command -v mkfs.ext4 >/dev/null 2>&1; then
        mkfs.ext4 -F -q "$LOOPDEV" >/dev/null 2>&1
    else
        echo "mkfs.ext4 not installed" >&2
        return 127
    fi
}

discard_attempt() {
    python3 - "$LOOPDEV" "$DEV_SIZE" <<'PY'
import fcntl, os, struct, sys
dev, size = sys.argv[1], int(sys.argv[2])
BLKDISCARD = 0x1277
BLKZEROOUT = 0x127F
try:
    fd = os.open(dev, os.O_WRONLY)
except OSError as e:
    print("discard open error:", e, file=sys.stderr)
    sys.exit(1)
try:
    rng = struct.pack("QQ", 0, size)
    try:
        fcntl.ioctl(fd, BLKDISCARD, rng)
    except OSError as e:
        if e.errno == 95:  # EOPNOTSUPP: try zeroout instead
            fcntl.ioctl(fd, BLKZEROOUT, rng)
        else:
            raise
except OSError as e:
    print("discard error:", e, file=sys.stderr)
    os.close(fd)
    sys.exit(1)
os.close(fd)
sys.exit(0)
PY
}

run_attempt() {
    # $1 = attempt kind
    case "$1" in
        write)   write_attempt ;;
        dd)      dd_attempt ;;
        mkfs)    mkfs_attempt ;;
        discard) discard_attempt ;;
        *) return 2 ;;
    esac
    return $?
}

mkdir -p "$(dirname "$OUT")"
echo "attempt,protection,exit_code,result" > "$OUT"
failed=0

for state in 0 1; do
    if [ "$state" = 1 ]; then label=protected; else label=unprotected; fi
    echo "1" > "$ATTR" 2>/dev/null || true
    if [ "$state" = 0 ]; then echo "0" > "$ATTR"; fi
    actual=$(cat "$ATTR")
    if [ "$actual" != "$state" ]; then
        echo "protection_test: could not set $ATTR to $state (got $actual)" >&2
        exit 2
    fi
    for attempt in write dd mkfs discard; do
        run_attempt "$attempt"
        rc=$?
        if [ "$rc" -eq 0 ]; then
            result=permitted
        else
            result=blocked
        fi
        echo "$attempt,$label,$rc,$result" >> "$OUT"
        expected=permitted
        if [ "$state" = 1 ]; then expected=blocked; fi
        if [ "$result" != "$expected" ]; then
            echo "protection_test: UNEXPECTED $attempt on $label device (exit $rc -> $result)" >&2
            failed=1
        fi
        echo "$attempt,$label: exit=$rc result=$result"
    done
done

echo "0" > "$ATTR" 2>/dev/null || true
echo "wrote $OUT"
exit "$failed"
