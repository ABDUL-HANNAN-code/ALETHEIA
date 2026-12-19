#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Drive the xv6 add-on tests inside QEMU.

Usage:
    xv6_qemu.py <xv6-dir> "<shell command>|<expected substring>" ...

The script boots xv6 with -nographic, waits for the shell prompt, sends each
command in turn and fails unless the expected substring appears in that
command's output before the next prompt (or a timeout).  It never prints the
whole boot log; only the matched lines and errors are shown.
"""

from __future__ import annotations

import os
import re
import select
import subprocess
import sys
import time

ANSI = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]")


class QemuXv6:
    def __init__(self, directory: str):
        self.directory = directory
        self.buffer = b""
        self.proc = subprocess.Popen(
            [
                "qemu-system-i386",
                "-nographic",
                "-monitor",
                "none",
                "-serial",
                "mon:stdio",
                "-drive",
                "file=fs.img,index=1,media=disk,format=raw",
                "-drive",
                "file=xv6.img,index=0,media=disk,format=raw",
                "-smp",
                "1",
                "-m",
                "512",
            ],
            cwd=directory,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
        )

    def _pump(self, timeout: float) -> str:
        deadline = time.time() + timeout
        chunk = b""
        while time.time() < deadline:
            ready, _, _ = select.select([self.proc.stdout], [], [], 0.05)
            if ready:
                data = os.read(self.proc.stdout.fileno(), 4096)
                if not data:
                    break
                self.buffer += data
                chunk += data
            elif b"$ " in self.buffer or b"init: starting sh" in self.buffer:
                break
        return ANSI.sub("", self.buffer.decode("latin-1", errors="replace"))

    def wait_boot(self, timeout: float = 30.0) -> str:
        deadline = time.time() + timeout
        while time.time() < deadline:
            text = self._pump(0.2)
            if "$ " in text and "init: starting sh" in text:
                # Give the shell a moment to settle before sending input.
                self._pump(0.3)
                return text
            if self.proc.poll() is not None:
                break
        raise RuntimeError("xv6 did not reach the shell prompt")

    def command(self, command: str, timeout: float = 20.0) -> str:
        if self.proc.poll() is not None:
            raise RuntimeError("QEMU exited before command: " + command)
        self.buffer = b""
        self.proc.stdin.write((command + "\n").encode())
        self.proc.stdin.flush()
        deadline = time.time() + timeout
        text = ""
        while time.time() < deadline:
            text = self._pump(0.2)
            # The shell prompt after the command's output means it is done.
            if "$ " in text.split(command, 1)[-1]:
                break
        else:
            raise RuntimeError(f"timeout waiting for {command!r}: {text!r}")
        return text

    def close(self) -> None:
        if self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait(timeout=3)


def main(argv: list[str]) -> int:
    if len(argv) < 3:
        print(__doc__, file=sys.stderr)
        return 2
    directory = os.path.abspath(argv[1])
    cases = []
    for spec in argv[2:]:
        if "|" not in spec:
            print(f"bad test spec (missing '|'): {spec}", file=sys.stderr)
            return 2
        command, expected = spec.split("|", 1)
        cases.append((command, expected))

    for name in ("xv6.img", "fs.img"):
        if not os.path.exists(os.path.join(directory, name)):
            print(f"missing {name} in {directory}; run `make -C xv6` first", file=sys.stderr)
            return 2

    vm = QemuXv6(directory)
    failed = 0
    try:
        boot = vm.wait_boot()
        if "cpu0: starting xv6" not in boot and "xv6" not in boot.lower():
            print("FAIL xv6 boot banner missing", file=sys.stderr)
            failed += 1
        for command, expected in cases:
            output = vm.command(command)
            lines = [ln.rstrip() for ln in output.splitlines() if ln.strip()]
            matched = [ln for ln in lines if expected in ln]
            interesting = [
                ln
                for ln in lines
                if ln.startswith(("vcheck:", "ptest:", "acqstat:"))
            ]
            if matched:
                for ln in interesting or matched:
                    print(f"ok   xv6 [{command}] {ln.strip()}")
            else:
                failed += 1
                print(f"FAIL xv6 [{command}] expected {expected!r}", file=sys.stderr)
                for ln in lines[-20:]:
                    print("     " + ln, file=sys.stderr)
    finally:
        vm.close()

    if failed:
        print(f"xv6 tests: {failed} failed", file=sys.stderr)
        return 1
    print("ALL XV6 TESTS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
