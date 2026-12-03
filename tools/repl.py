#!/usr/bin/env python3
"""Janet REPL on the board over USB, without resetting it.

Usage: tools/repl.py [--push PATH]... [file.janet ...]
--push copies a file or a folder (with its subfolders) to /spiffs on the board, keeping the
folder's name: `--push art/icons` writes /spiffs/icons/.... Paths inside janet/ keep their place
relative to janet/, as when flashing. Then .janet files are sent as if typed, and the REPL is
interactive. Exit with Ctrl-D.
Port: $ESPPORT, or the only USB serial port found (/dev/cu.usbmodem* on macOS, /dev/ttyACM* on Linux).
"""
import argparse
import glob
import os
import re
import readline  # noqa: F401  line editing and history for input()
import sys
import threading
import time

import serial

JANET_DIR = os.path.realpath(os.path.join(os.path.dirname(__file__), "..", "janet"))
MAX_NAME = 30  # CONFIG_SPIFFS_OBJ_NAME_LEN is 32: leading "/" and the final NUL included
CHUNK = 900  # raw bytes per (file/write ...) line: at most ~3.6 KB once escaped, under the 4 KB buffer
PROMPT = re.compile(rb"repl:\d+:[^\n]*> $")

args = argparse.ArgumentParser(description=__doc__.splitlines()[0])
args.add_argument("--push", action="append", default=[], metavar="PATH", help="file or folder to copy to /spiffs")
args.add_argument("files", nargs="*", help=".janet files to send before the REPL")
args = args.parse_args()

port = serial.Serial()
port.port = os.environ.get("ESPPORT")
if not port.port:
    found = sorted(glob.glob("/dev/cu.usbmodem*") + glob.glob("/dev/ttyACM*"))
    if len(found) != 1:
        sys.exit(f"set ESPPORT to the board's serial port; found: {', '.join(found) or 'none'}")
    port.port = found[0]
port.timeout = 0.1
# RTS high with DTR low resets the ESP32-S3. The OS raises both on open, then pyserial applies DTR
# before RTS: start with DTR high so that state never happens, and lower it after.
port.dtr, port.rts = True, False
port.open()
port.dtr = False


def janet_string(data):
    """A Janet string literal holding these exact bytes."""
    out = []
    for b in data:
        if 0x20 <= b < 0x7F and b not in (0x22, 0x5C):  # printable, not " or \
            out.append(chr(b))
        else:
            out.append(f"\\x{b:02x}")
    return '"' + "".join(out) + '"'


def files_to_push(path):
    """(local file, name on the board) pairs; hidden files such as .DS_Store are skipped."""
    path = os.path.realpath(path)
    inside_janet = path == JANET_DIR or path.startswith(JANET_DIR + os.sep)
    base = JANET_DIR if inside_janet else os.path.dirname(path)
    if os.path.isfile(path):
        found = [path]
    else:
        found = []
        for root, dirs, names in os.walk(path):
            dirs[:] = sorted(d for d in dirs if not d.startswith("."))
            found += [os.path.join(root, n) for n in sorted(names) if not n.startswith(".")]
    return [(f, os.path.relpath(f, base).replace(os.sep, "/")) for f in found]


def send(line, timeout=30):
    """Send one line and return the device output up to the next prompt.

    The board drops input when its 4096-byte USB buffer is full, and the REPL prints a prompt each
    time it reads a line: waiting for it keeps at most one line in flight."""
    port.write(line.encode() + b"\n")
    end, out = time.time() + timeout, b""
    while time.time() < end:
        out += port.read(4096)
        if PROMPT.search(out):
            return out.decode(errors="replace")
    return out.decode(errors="replace")


def errors_in(output):
    return [l.strip() for l in output.splitlines() if "error:" in l]


def push(local, name):
    data = open(local, "rb").read()
    remote = "/spiffs/" + name
    lit = janet_string(remote.encode())
    out = send(f"(def push-file (file/open {lit} :wb))")
    for i in range(0, len(data), CHUNK):
        if errors_in(out):
            send("(when push-file (file/close push-file))")
            sys.exit(f"push {local} -> {remote} failed: {errors_in(out)[0]}")
        out = send(f"(file/write push-file {janet_string(data[i:i + CHUNK])})")
    # Read the file back: a size or byte-sum mismatch means the copy is broken
    out = send(f'(file/close push-file) (let [d (slurp {lit})] (print "pushed:" (length d) ":" (sum d)))')
    expected = f"pushed:{len(data)}:{sum(data)}"
    if expected not in out.splitlines():
        sys.exit(f"push {local} -> {remote} failed: {(errors_in(out) or [out.strip() or 'no answer'])[0]}")
    print(f"{local} -> {remote} ({len(data)} bytes)")


port.read(100000)
send("")  # wait for a fresh prompt
if args.push:
    pairs = [p for path in args.push for p in files_to_push(path)]
    too_long = [name for _, name in pairs if len(name) > MAX_NAME]
    if too_long:
        sys.exit(f"names longer than {MAX_NAME} characters cannot be stored on SPIFFS: {', '.join(too_long)}")
    for local, name in pairs:
        push(local, name)
    send("(lv/drop-image-cache)")  # replaced images must be decoded again

# shortcut: a single source line over 4 KB would still overflow the board's buffer; split such lines if it happens
for path in args.files:
    with open(path, encoding="utf-8") as f:
        for line in f.read().rstrip("\n").splitlines():
            sys.stdout.write(send(line))
            sys.stdout.flush()


def print_device_output():
    while True:
        data = port.read(1024)
        if data:
            sys.stdout.write(data.decode(errors="replace"))
            sys.stdout.flush()


threading.Thread(target=print_device_output, daemon=True).start()
port.write(b"\n")  # fresh prompt

try:
    while True:
        port.write(input().encode() + b"\n")
except (EOFError, KeyboardInterrupt):
    print()
