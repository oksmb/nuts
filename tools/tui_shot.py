#!/usr/bin/env python3
"""
Drive the board's USB menus and save what they look like.

  tools/tui_shot.py shot:home.png down ok wait:1 shot:run1.png text

Steps: up down left right ok esc, any single character, wait:SECONDS, until:TEXT[:SECONDS],
pick:NAME (move down to that line of a list), shot:FILE.png, text (print the screen),
stats (bytes and full repaints since the last one).
--size COLSxROWS sets the terminal's size. Starts from the home screen; needs PIL, which
ufbt's Python has.
"""
import argparse
import os
import re
import sys
import time

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError:
    py = os.path.expanduser("~/.ufbt/toolchain/x86_64-linux/bin/python3")
    if os.path.exists(py) and os.path.realpath(sys.executable) != os.path.realpath(py):
        os.execv(py, [py] + sys.argv)
    sys.exit("needs PIL")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nuts_term

KEYS = {"up": "\x1b[A", "down": "\x1b[B", "right": "\x1b[C", "left": "\x1b[D", "ok": "\r", "esc": "\x1b"}
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"
DOTS = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"  # has braille, which the curves use
CW, CH = 10, 20


def rgb(n):
    if n >= 232:
        return (8 + (n - 232) * 10,) * 3
    n -= 16
    return tuple(0 if v == 0 else 55 + 40 * v for v in (n // 36, n // 6 % 6, n % 6))


class Screen:
    def __init__(self, term, cols, rows):
        self.t, self.cols, self.rows = term, cols, rows
        self.r = self.c = 0
        self.attr = ((204, 204, 204), False)
        self.buf, self.bytes, self.clears = "", 0, 0
        self.clear()

    def clear(self):
        self.cell = [[(" ", self.attr)] * self.cols for _ in range(self.rows)]

    def sgr(self, args):
        a = [int(x or 0) for x in args.split(";")]
        fg, rev = self.attr
        while a:
            v = a.pop(0)
            if v == 0:
                fg, rev = (204, 204, 204), False
            elif v == 1:
                fg = (255, 255, 255)
            elif v == 7:
                rev = True
            elif v == 38 and a[:1] == [5]:
                fg, a = rgb(a[1]), a[2:]
        self.attr = (fg, rev)

    def pump(self, seconds):
        end = time.time() + seconds
        while True:
            left = end - time.time()
            if left <= 0:
                return
            s = self.t.read(min(left, 0.1))
            self.bytes += len(s.encode())
            self.feed(s)

    def feed(self, s):
        s, self.buf = self.buf + s, ""
        i = 0
        while i < len(s):
            ch = s[i]
            if ch == "\x1b":
                m = re.compile(r"\x1b\[([?0-9;]*)([A-Za-z])").match(s, i)
                if not m:
                    if len(s) - i < 16:
                        self.buf = s[i:]
                        return
                    i += 1
                    continue
                p, k = m.groups()
                i = m.end()
                n = [int(x or 0) for x in p.strip("?").split(";")]
                if k == "H":
                    self.r = min(max(n[0], 1), self.rows) - 1
                    self.c = min(max(n[1] if len(n) > 1 else 1, 1), self.cols) - 1
                elif k == "m":
                    self.sgr(p)
                elif k == "J" and n[0] == 2:
                    self.clear()
                    self.clears += 1
                elif k == "n" and n[0] == 6:
                    self.t.write("\x1b[%d;%dR" % (self.r + 1, self.c + 1))
                continue
            i += 1
            if ch == "\r":
                self.c = 0
            elif ch == "\n":
                self.r += 1
                if self.r == self.rows:
                    self.r -= 1
                    self.cell = self.cell[1:] + [[(" ", self.attr)] * self.cols]
            elif ch >= " " and self.c < self.cols:
                self.cell[self.r][self.c] = (ch, self.attr)
                self.c += 1

    def text(self):
        return "\n".join("".join(c for c, _ in row).rstrip() for row in self.cell)

    def save(self, path):
        im = Image.new("RGB", (self.cols * CW, self.rows * CH), (18, 18, 18))
        d = ImageDraw.Draw(im)
        f, dots = ImageFont.truetype(FONT, 16), ImageFont.truetype(DOTS, 14)
        for r, row in enumerate(self.cell):
            for c, (ch, (fg, rev)) in enumerate(row):
                x, y = c * CW, r * CH
                if rev:
                    d.rectangle((x, y, x + CW - 1, y + CH - 1), fill=fg)
                if ch != " ":
                    d.text((x, y), ch, font=dots if "\u2800" <= ch < "\u2900" else f, fill=(18, 18, 18) if rev else fg)
        im.save(path)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port")
    ap.add_argument("--serial")
    ap.add_argument("--size", default="100x30")
    ap.add_argument("steps", nargs="+")
    a = ap.parse_args()
    cols, rows = map(int, a.size.split("x"))
    t = nuts_term.Term(a.port or nuts_term.find_port(a.serial))
    t.write("\x1d\x03\r")
    t.read(2, until=nuts_term.PROMPT)
    s = Screen(t, cols, rows)
    t.write("tui\r")
    s.pump(1)
    s.bytes = s.clears = 0
    for st in a.steps:
        k, _, v = st.partition(":")
        if k in KEYS or len(st) == 1:
            t.write(KEYS.get(k, st))
            s.pump(0.35)
        elif k == "wait":
            s.pump(float(v))
        elif k == "pick":
            for _ in range(30):
                on = "".join("".join(c if at[1] else " " for c, at in row) + "\n" for row in s.cell)
                if re.search(r"^\s*" + re.escape(v) + r"\s*$", on, re.M):
                    break
                t.write(KEYS["down"])
                s.pump(0.35)
            else:
                sys.exit("not in the list: " + v)
        elif k == "until":
            want, _, secs = v.partition(":")
            end = time.time() + float(secs or 30)
            while want not in s.text() and time.time() < end:
                s.pump(0.2)
            if want not in s.text():
                print("not seen: " + want)
        elif k == "shot":
            s.save(v)
        elif k == "text":
            print(s.text())
        elif k == "stats":
            print("%d bytes, %d full repaints" % (s.bytes, s.clears))
            s.bytes = s.clears = 0
        else:
            sys.exit("unknown step " + st)
    t.close()


if __name__ == "__main__":
    main()
