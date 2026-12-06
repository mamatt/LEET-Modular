#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Flash a whole rack of LEET-Modular boards one by one over DFU.

The script waits until a board shows up in DFU mode (USB id 0483:df11),
flashes it, then waits for the next one. Just swap boards: put one in DFU,
it gets flashed, unplug it, plug the next one in DFU, ...

Usage:
    python3 flash_rack.py            # flash boards until Ctrl-C
    python3 flash_rack.py 10         # stop after 10 successful flashes

Requires `lsusb` on PATH (linux) and a pre-built firmware (run `pio run`
once first). The board must be in DFU (the board's DFU entry procedure).
"""

import os
import re
import subprocess
import sys
import time

# DFU usb id used by the Sipeed Longan Nano (build.hwids in the gd32v
# platform board json: 0x28e9:0x0189 "GD32 DFU Bootloader (Longan Nano)")
DFU_RE = re.compile(r"28e9:0189", re.I)

FW_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "generic"))
PIO = os.path.expanduser("~/.platformio/penv/bin/pio")


def dfu_present():
    try:
        out = subprocess.run(["lsusb"], capture_output=True, text=True).stdout
    except Exception:
        return False
    return any(DFU_RE.search(line) for line in out.splitlines())


def flash_one():
    """Build (if needed) + upload. Returns True on success."""
    cmd = [PIO, "run", "-t", "upload", "-e", "sipeed-longan-nano"]
    env = dict(os.environ)
    env["PATH"] = os.path.expanduser("~/.platformio/penv/bin") + os.pathsep + env.get("PATH", "")
    r = subprocess.run(cmd, cwd=FW_DIR, env=env)
    return r.returncode == 0


def main():
    target = None
    if len(sys.argv) > 1:
        try:
            target = int(sys.argv[1])
        except ValueError:
            print("usage: flash_rack.py [N]")
            sys.exit(1)

    if not os.path.exists(PIO):
        print("pio not found at %s" % PIO)
        sys.exit(1)

    done = 0
    failed = 0
    print("LEET-Modular rack flasher")
    print("  firmware : %s" % FW_DIR)
    if target:
        print("  stop after %d successful flash(es)" % target)
    print("Put a board in DFU to start. Ctrl-C to abort.\n")

    try:
        while True:
            if target and done >= target:
                break
            # wait for a board in DFU
            print("Waiting for a board in DFU ...", flush=True)
            while not dfu_present():
                time.sleep(1)
            time.sleep(1)  # let the usb device settle
            print("DFU board detected -> flashing ...", flush=True)
            if flash_one():
                done += 1
                print("  OK  (total: %d%s)" % (
                    done, "/%d" % target if target else ""), flush=True)
            else:
                failed += 1
                print("  FAILED - check the board, then put it (or the next) in DFU",
                      flush=True)
    except KeyboardInterrupt:
        print("\nAborted.")
    print("\nDone: %d flashed, %d failed." % (done, failed))


if __name__ == "__main__":
    main()
