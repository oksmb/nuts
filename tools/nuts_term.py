#!/usr/bin/env python3
"""
Type commands into a Nuts board's text console over USB, from a script.

  tools/nuts_term.py caps "tdr"                 run commands, print what comes back
  tools/nuts_term.py --for 20 remote            keep a live command running for 20 s, then stop it
  tools/nuts_term.py --leave remote             start it and leave it running

Standard library only. With more than one board on USB, pick one with --port or --serial.
"""
import argparse
import glob
import os
import re
import select
import sys
import termios
import time
import tty

PROMPT = "nuts> "


def find_port(serial=None):
    ports = [p for p in sorted(glob.glob("/dev/serial/by-id/*Nuts*")) if not serial or serial in p]
    if len(ports) != 1:
        sys.exit("expected one Nuts board, found %d:\n%s" % (len(ports), "\n".join(ports)))
    return ports[0]


class Term:
    def __init__(self, port):
        self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY)
        tty.setraw(self.fd)
        termios.tcflush(self.fd, termios.TCIFLUSH)

    def write(self, data):
        os.write(self.fd, data if isinstance(data, bytes) else data.encode())

    def read(self, seconds, until=None):
        end, out = time.time() + seconds, b""
        while time.time() < end:
            if select.select([self.fd], [], [], 0.05)[0]:
                out += os.read(self.fd, 4096)
            elif until and out.endswith(until.encode()):
                break
        return out.decode("utf-8", "replace")

    def close(self):
        os.close(self.fd)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port")
    ap.add_argument("--serial", help="part of the board's USB serial number")
    ap.add_argument("--timeout", type=float, default=60, help="longest wait per command (default 60 s)")
    ap.add_argument("--for", dest="run_for", type=float, help="stop a live command after this many seconds")
    ap.add_argument("--leave", action="store_true", help="do not wait for or stop the last command")
    ap.add_argument("commands", nargs="+")
    a = ap.parse_args()
    t = Term(a.port or find_port(a.serial))
    t.write(b"\x1d\x03\r")  # Ctrl-] : from the menus to the command line
    t.read(3, PROMPT)
    t.write(b"ansi off\r")
    t.read(2, PROMPT)
    for i, c in enumerate(a.commands):
        t.write(c + "\r")
        if a.leave and i == len(a.commands) - 1:
            print(t.read(1.0))
            break
        out = t.read(a.run_for or a.timeout, PROMPT)
        if a.run_for and not out.endswith(PROMPT):
            t.write(b"\x03")
            out += t.read(5, PROMPT)
        print(re.sub(r"\x1b\[[0-9;?]*[A-Za-z]", "", out).replace("\r", ""))
    t.close()


if __name__ == "__main__":
    main()
