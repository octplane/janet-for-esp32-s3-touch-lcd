#!/usr/bin/env python3
"""Janet REPL on the board over USB, without resetting it.

Usage: tools/repl.py [file.janet ...]
Files are sent first, as if typed, then the REPL is interactive. Exit with Ctrl-D.
Port: $ESPPORT, default /dev/cu.usbmodem20301.
"""
import os
import readline  # noqa: F401  line editing and history for input()
import sys
import threading

import serial

port = serial.Serial()
port.port = os.environ.get("ESPPORT", "/dev/cu.usbmodem20301")
port.timeout = 0.1
# RTS high with DTR low resets the ESP32-S3. The OS raises both on open, then pyserial applies DTR
# before RTS: start with DTR high so that state never happens, and lower it after.
port.dtr, port.rts = True, False
port.open()
port.dtr = False


def print_device_output():
    while True:
        data = port.read(1024)
        if data:
            sys.stdout.write(data.decode(errors="replace"))
            sys.stdout.flush()


threading.Thread(target=print_device_output, daemon=True).start()

for path in sys.argv[1:]:
    with open(path, "rb") as f:
        port.write(f.read().rstrip(b"\n") + b"\n")
port.write(b"\n")  # fresh prompt

try:
    while True:
        port.write(input().encode() + b"\n")
except (EOFError, KeyboardInterrupt):
    print()
