#!/usr/bin/env python3
"""
Drive the Flipper Zero from a PC over its own USB port, to test the Nuts app.

  tools/flipper.py install                 build output nuts/dist/nuts.fap -> SD card
  tools/flipper.py do launch wait:3 shot:home.png right ok wait:1 shot:run1.png
  tools/flipper.py push fw/ch32v307/build/nuts.bin /ext/apps_data/nuts/nuts.bin
  tools/flipper.py flash-board             upload the board firmware and flash it from the app

Steps for `do`:
  launch, exit          start the Nuts app; leave it (Back until it has closed)
  up down left right ok back     short press; key:long for a long one, key*3 to repeat
  wait:SECONDS          pause
  shot:FILE.png         save the screen (scaled up 4x)

Needs pyserial. ufbt ships one, and this script re-runs itself with ufbt's Python if
the system's does not have it.
"""
import argparse
import glob
import hashlib
import os
import struct
import sys
import time
import zlib

try:
    import serial
except ImportError:
    py = os.path.expanduser("~/.ufbt/toolchain/x86_64-linux/bin/python3")
    if os.path.exists(py) and os.path.realpath(sys.executable) != os.path.realpath(py):
        os.execv(py, [py] + sys.argv)
    sys.exit("needs pyserial")

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
APP = "/ext/apps/GPIO/nuts.fap"
BOARD_BIN = "/ext/apps_data/nuts/nuts.bin"
KEYS = {"up": 0, "down": 1, "right": 2, "left": 3, "ok": 4, "back": 5}
PRESS, RELEASE, SHORT, LONG = 0, 1, 2, 3
# PB.Main content fields (flipperzero-protobuf, flipper.proto)
F_WRITE, F_MD5, F_MD5_RESP, F_MKDIR = 11, 14, 15, 13
F_APP_START, F_LOCK, F_LOCK_RESP, F_STOP = 16, 17, 18, 19
F_SCREEN_ON, F_SCREEN_OFF, F_FRAME, F_INPUT = 20, 21, 22, 23


def varint(n):
    out = bytearray()
    while True:
        out.append((n & 0x7F) | (0x80 if n > 0x7F else 0))
        n >>= 7
        if not n:
            return bytes(out)


def field(num, val):
    if isinstance(val, int):
        return varint(num << 3) + varint(val)
    if isinstance(val, str):
        val = val.encode()
    return varint(num << 3 | 2) + varint(len(val)) + val


def parse(buf):
    out, i = {}, 0

    def rd():
        nonlocal i
        n = s = 0
        while True:
            b = buf[i]
            i += 1
            n |= (b & 0x7F) << s
            s += 7
            if not b & 0x80:
                return n

    while i < len(buf):
        tag = rd()
        if tag & 7 == 0:
            out[tag >> 3] = rd()
        elif tag & 7 == 2:
            n = rd()
            out[tag >> 3] = bytes(buf[i:i + n])
            i += n
        else:
            raise ValueError("unexpected protobuf wire type")
    return out


def png(path, rows, scale=4):
    w = len(rows[0]) * scale
    raw = b"".join((b"\0" + b"".join(bytes([0 if p else 255]) * scale for p in r)) * scale for r in rows)

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, len(rows) * scale, 8, 0, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


class Flipper:
    def __init__(self, port=None):
        if port is None:
            found = glob.glob("/dev/serial/by-id/*Flipper*")
            if len(found) != 1:
                sys.exit(f"expected one Flipper on USB, found {len(found)}: use --port")
            port = found[0]
        self.s = serial.Serial(port, 230400, timeout=0.05)
        self.buf, self.id, self.frame, self.streaming = bytearray(), 0, None, False
        self.s.write(b"\r")
        self._until(b">: ")
        while self.s.read(256):  # banner and prompts: until quiet
            pass
        self.s.write(b"start_rpc_session\r")
        self._until(b"start_rpc_session\r\n")

    def _until(self, mark, timeout=5):
        end, got = time.time() + timeout, b""
        while mark not in got:
            if time.time() > end:
                sys.exit(f"Flipper CLI did not answer (got {got[-80:]!r})")
            got += self.s.read(1)

    def _message(self):
        """One decoded message from the stream, or None."""
        self.buf += self.s.read(max(1, self.s.in_waiting))
        n = s = 0
        for i, b in enumerate(self.buf[:5]):
            n |= (b & 0x7F) << s
            s += 7
            if not b & 0x80:
                if len(self.buf) < i + 1 + n:
                    return None
                msg = parse(self.buf[i + 1:i + 1 + n])
                del self.buf[:i + 1 + n]
                if F_FRAME in msg:
                    self.frame = parse(msg[F_FRAME]).get(1)
                return msg
        return None

    def request(self, num, body=b"", more=False, reply=True, timeout=15, ok=(0,)):
        if not more or not getattr(self, "chain", False):
            if not getattr(self, "chain", False):
                self.id += 1
        self.chain = more
        m = field(1, self.id) + (field(3, 1) if more else b"") + field(num, body)
        self.s.write(varint(len(m)) + m)
        if more or not reply:
            return None
        end = time.time() + timeout
        while time.time() < end:
            r = self._message()
            if r and r.get(1, 0) == self.id and F_FRAME not in r:
                if r.get(2, 0) not in ok:
                    raise RuntimeError(f"Flipper refused request {num}: status {r.get(2)}")
                return r
        raise RuntimeError(f"no reply to request {num}")

    def pump(self, seconds):
        end = time.time() + seconds
        while time.time() < end:
            self._message()

    def key(self, name, long=False):
        k = KEYS[name]
        for t in (PRESS, LONG if long else SHORT, RELEASE):
            self.request(F_INPUT, field(1, k) + field(2, t))
        self.pump(0.15)

    def app_running(self):
        r = self.request(F_LOCK)
        return bool(parse(r.get(F_LOCK_RESP, b"")).get(1, 0))

    def launch(self):
        if self.app_running():
            sys.exit("an app is already open on the Flipper: close it first")
        self.request(F_APP_START, field(1, APP))

    def leave(self):
        for _ in range(12):
            if not self.app_running():
                return
            self.key("back")
            self.pump(0.4)
        sys.exit("the app did not close")

    def shot(self, path):
        if not self.streaming:
            self.request(F_SCREEN_ON)
            self.streaming = True
        self.frame = None
        end = time.time() + 1.5  # a frame arrives when the screen is drawn; take the latest
        while time.time() < end and self.frame is None:
            self._message()
        if self.frame is None:  # static screen: restarting the stream sends it again
            self.request(F_SCREEN_OFF)
            self.request(F_SCREEN_ON)
            end = time.time() + 3
            while self.frame is None and time.time() < end:
                self._message()
        if self.frame is None:
            raise RuntimeError("no screen frame")
        f = self.frame
        os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
        png(path, [[f[(y // 8) * 128 + x] >> (y & 7) & 1 for x in range(128)] for y in range(64)])

    def push(self, src, dst):
        data = open(src, "rb").read()
        want = hashlib.md5(data).hexdigest().encode()
        for i in range(1, len(dst.split("/")) - 2):  # mkdir parents under /ext
            self.request(F_MKDIR, field(1, "/".join(dst.split("/")[:i + 2])), ok=(0, 6))
        chunks = [data[i:i + 512] for i in range(0, len(data), 512)] or [b""]
        for i, c in enumerate(chunks):
            self.request(F_WRITE, field(1, dst) + field(2, field(4, c)), more=i + 1 < len(chunks), timeout=60)
        got = parse(self.request(F_MD5, field(1, dst), timeout=30).get(F_MD5_RESP, b"")).get(1)
        if got != want:
            sys.exit(f"{dst}: checksum mismatch after upload")
        print(f"{dst}: {len(data)} bytes, checksum ok")

    def close(self):
        if self.streaming:
            self.request(F_SCREEN_OFF)
        self.request(F_STOP, reply=False)
        self.s.flush()
        self.s.close()


def steps(fl, todo):
    for st in todo:
        name, _, arg = st.partition(":")
        name, _, times = name.partition("*")
        if name in KEYS:
            for _ in range(int(times or 1)):
                fl.key(name, arg == "long")
        elif name == "wait":
            fl.pump(float(arg))
        elif name == "shot":
            fl.shot(arg)
        elif name == "launch":
            fl.launch()
        elif name == "exit":
            fl.leave()
        else:
            sys.exit(f"unknown step '{st}'")


def flash_board(fl, path, shot):
    """Through the app: Settings, Flash Board FW, nuts.bin (preselected), confirm."""
    fl.push(path, BOARD_BIN)
    steps(fl, ["launch", "wait:3", "left", "ok", "wait:0.5", "up*2", "ok", "wait:1.5", "ok", "wait:1.5", "ok"])
    fl.shot(shot)
    last, still, end = fl.frame, time.time(), time.time() + 150
    while time.time() < end and time.time() - still < 8:  # the progress bar moves until it is over
        fl.pump(0.5)
        if fl.frame != last:
            last, still = fl.frame, time.time()
    fl.shot(shot)
    fl.leave()
    print(f"done: check {shot}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="the Flipper's serial port (default: found by name)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("install")
    p = sub.add_parser("do")
    p.add_argument("steps", nargs="+")
    p = sub.add_parser("flash-board")
    p.add_argument("bin", nargs="?", default=os.path.join(ROOT, "fw", "ch32v307", "build", "nuts.bin"))
    p.add_argument("--shot", default="bench/flash.png", help="screenshot of the outcome")
    p = sub.add_parser("push")
    p.add_argument("src")
    p.add_argument("dst")
    a = ap.parse_args()
    fl = Flipper(a.port)
    try:
        if a.cmd == "install":
            fl.push(os.path.join(ROOT, "nuts", "dist", "nuts.fap"), APP)
        elif a.cmd == "push":
            fl.push(a.src, a.dst)
        elif a.cmd == "flash-board":
            flash_board(fl, a.bin, a.shot)
        else:
            steps(fl, a.steps)
    finally:
        fl.close()


if __name__ == "__main__":
    main()
