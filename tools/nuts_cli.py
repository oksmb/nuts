#!/usr/bin/env python3
"""
Nuts from a laptop: runs the board's tests over the same wire protocol the
Flipper app uses (nuts/proto/nuts_proto.h).

  nuts_cli.py --port /dev/ttyUSB0 link
  nuts_cli.py --port COM5 ber --ber-speed 10G --ber-time 60
  nuts_cli.py --port /dev/ttyUSB0 ping --target 1.1.1.1 --seconds 10
  nuts_cli.py --port /dev/ttyACM0 loss --ber-time 60   (needs a Nuts remote peer
                                         at the far end of the cable)
  nuts_cli.py --sim tdr --json            (simulated board, no hardware)

Connections:
  - a 3.3 V USB-serial adapter on the board's Flipper header: adapter TX to
    pin 13, RX to pin 14, GND to pin 8 (board powered from USB-C or 5 V on
    pin 1). Useful for bring-up without a Flipper.
  - the board's own USB-C port: it appears as a USB serial port (/dev/ttyACM0,
    /dev/cu.usbmodem..., COMx; the baud rate does not matter). The board answers
    whichever of the Flipper and USB spoke first, until that one has been quiet
    for 5 s.

For typing commands by hand, open the same port in a terminal (PuTTY, screen,
minicom) instead and press Enter: the board has a text console too.

Needs pyserial for --port (pip install pyserial). Exit status: 0 pass or
info, 1 fail, 2 no answer from the board.
"""
import argparse
import ipaddress
import json
import os
import struct
import subprocess
import sys
import time

# ---- wire protocol ---------------------------------------------------------
BAUD = 230400
VERSION = 2
END, ESC, ESC_END, ESC_ESC = 0xC0, 0xDB, 0xDC, 0xDD
CMD_HELLO, CMD_START, CMD_STOP = 0x01, 0x02, 0x03
EVT_HELLO, EVT_REPORT, EVT_TDR, EVT_DONE, EVT_TEXT = 0x81, 0x82, 0x83, 0x84, 0x88

TASKS = {"selftest": 1, "sfp": 2, "link": 3, "tdr": 4, "ber": 5, "blink": 6, "switch": 7,
         "ip": 8, "ping": 9, "extip": 10, "sniffer": 11, "remote": 12,
         "bringup": 13, "loss": 14, "dns": 20, "watch": 21}
RESULTS = ["info", "pass", "fail", "stopped"]
TDR_STATUS = ["ok", "open", "short", "fail", "unknown", "low impedance", "high impedance",
              "shorted to 1,2", "shorted to 3,6", "shorted to 4,5", "shorted to 7,8",
              "split with 1,2", "split with 3,6", "split with 4,5", "split with 7,8",
              "split with or shorted to 1,2", "split with or shorted to 3,6",
              "split with or shorted to 4,5", "split with or shorted to 7,8"]
PAIRS = ["1,2", "3,6", "4,5", "7,8"]

SPD = {"10M": 1 << 1, "100M": 1 << 3, "1G": 1 << 5, "2.5G": 1 << 6, "5G": 1 << 7, "10G": 1 << 8,
       "auto": 0x1FF}

CONFIG = struct.Struct("<B4s4s4s4s4sBHHH")  # NpConfig, up to blink_ms; the board takes it short
CONFIG_REST = struct.Struct("<IHBH")  # run_all_mask, speed_mask, tdr_always, vlan
TDR = struct.Struct("<BB28s" + "BHbHb" * 4 + "BH256s")  # NpTdr


def crc16(data):
    """CRC-16/CCITT-FALSE, as np_crc16()."""
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def encode(ftype, payload=b""):
    body = bytes([ftype]) + payload
    body += struct.pack("<H", crc16(body))
    out = bytearray([END])
    for b in body:
        out += bytes([ESC, ESC_END]) if b == END else bytes([ESC, ESC_ESC]) if b == ESC else bytes([b])
    out.append(END)
    return bytes(out)


class Decoder:
    def __init__(self):
        self.buf, self.esc, self.bad = bytearray(), False, False

    def feed(self, data):
        """Yields (type, payload) for every complete frame with a good CRC."""
        for b in data:
            if b == END:
                if not self.bad and not self.esc and len(self.buf) >= 3:
                    body, want = bytes(self.buf[:-2]), self.buf[-2] | self.buf[-1] << 8
                    if crc16(body) == want:
                        yield body[0], body[1:]
                self.buf, self.esc, self.bad = bytearray(), False, False
            elif self.esc:
                self.esc = False
                if b in (ESC_END, ESC_ESC):
                    self.buf.append(END if b == ESC_END else ESC)
                else:
                    self.bad = True
            elif b == ESC:
                self.esc = True
            else:
                self.buf.append(b)


def ip4(text):
    return ipaddress.IPv4Address(text).packed


def config(a):
    static = a.static is not None
    if static:
        net = ipaddress.IPv4Interface(a.static)
        ip, mask = net.ip.packed, net.netmask.packed
    else:
        ip, mask = ip4("192.168.1.250"), ip4("255.255.255.0")
    target = {"gw": "0.0.0.0", "dns": "255.255.255.255"}.get(a.target, a.target)
    return CONFIG.pack(int(static), ip, mask, ip4(a.gw), ip4(a.dns), ip4(target), a.nvp,
                       SPD[a.ber_speed], a.ber_time, a.blink_ms) + CONFIG_REST.pack(0, 0, 0, a.vlan)


# ---- transports ------------------------------------------------------------
class SerialLink:
    def __init__(self, port):
        try:
            import serial
        except ImportError:
            sys.exit("--port needs pyserial: pip install pyserial")
        self.s = serial.Serial(port, BAUD, timeout=0.05)

    def read(self):
        return self.s.read(4096)

    def write(self, data):
        self.s.write(data)

    def close(self):
        self.s.close()


class SimLink:
    """tests/build/sim_board: the instrument core against a simulated board."""

    def __init__(self, module, peer=False):
        exe = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tests", "build", "sim_board")
        if not os.path.exists(exe):
            sys.exit("build the simulator first: make -C tests build/sim_board")
        args = [exe, module] + (["peer"] if peer else [])
        self.p = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        os.set_blocking(self.p.stdout.fileno(), False)

    def read(self):
        time.sleep(0.02)
        return self.p.stdout.read() or b""

    def write(self, data):
        self.p.stdin.write(data)
        self.p.stdin.flush()

    def close(self):
        self.p.stdin.close()
        self.p.wait(timeout=5)


# ---- running a test --------------------------------------------------------
def parse_tdr(payload, feet):
    f = TDR.unpack(payload)
    valid, busy, msg = f[0], f[1], f[2].split(b"\0")[0].decode(errors="replace")
    pairs = []
    for i in range(4):
        status, dist_dm, amp, _, _ = f[3 + 5 * i: 8 + 5 * i]
        dist = dist_dm / 10 * (3.28084 if feet else 1)
        pairs.append({"pair": PAIRS[i], "status": TDR_STATUS[status] if status < len(TDR_STATUS) else str(status),
                      "distance": round(dist, 1), "near": dist_dm == 1, "amplitude": amp})
    n, step = f[23], f[24]
    raw = f[25]
    trace = [[struct.unpack("b", raw[p * 64 + k: p * 64 + k + 1])[0] for k in range(n)] for p in range(4)]
    return {"valid": bool(valid), "busy": bool(busy), "msg": msg, "pairs": pairs,
            "trace_step": round(step / 10 * (3.28084 if feet else 1), 2) if n else None,
            "trace": trace if n else None}


def show_tdr(t, unit):
    if not t["valid"]:
        return t["msg"] or ("measuring..." if t["busy"] else "no result")
    lines = [f"({t['msg']})"] if t["msg"] else []  # multi-gig: the PHY measured distance itself
    for p in t["pairs"]:
        if p["status"] == "ok":
            where = f", length {p['distance']:.1f} {unit}" if p["distance"] else ""
        elif p["status"] in ("fail", "unknown"):
            where = ""
        else:
            where = (" at <3 ft" if unit == "ft" else " at <1 m") if p["near"] else f" at {p['distance']:.1f} {unit}"
        lines.append(f"pair {p['pair']}: {p['status']}{where} (amplitude {p['amplitude']:+d})")
    if t["trace"]:
        bars = " ▁▂▃▄▅▆▇█"
        lines.append(f"trace, {t['trace_step']} {unit} per step:")
        for p, tr in zip(PAIRS, t["trace"]):
            lines.append(f" {p} " + "".join(bars[min(8, abs(v) * 8 // 100)] for v in tr))
    return "\n".join(lines)


def run(a):
    link = SimLink(a.module, a.peer) if a.sim else SerialLink(a.port)
    dec = Decoder()
    tty = sys.stdout.isatty() and not a.json
    out = {"task": a.test, "fw": None, "result": None, "report": "", "tdr": None}
    unit = "ft" if a.feet else "m"
    try:
        # say hello until the board answers (it may be booting)
        t0 = time.time()
        while out["fw"] is None and time.time() - t0 < 3:
            link.write(encode(CMD_HELLO))
            t1 = time.time()
            while out["fw"] is None and time.time() - t1 < 0.3:
                for ftype, pl in dec.feed(link.read()):
                    if ftype == EVT_HELLO and len(pl) >= 13:
                        if pl[0] != VERSION:
                            sys.exit(f"board speaks protocol {pl[0]}, this tool {VERSION}")
                        out["fw"] = pl[1:13].split(b"\0")[0].decode()
        if out["fw"] is None:
            print("no answer from the board", file=sys.stderr)
            return 2
        if a.test == "hello":
            print(json.dumps(out) if a.json else f"Nuts board firmware {out['fw']}")
            return 0

        task = TASKS[a.test]
        link.write(encode(CMD_START, bytes([task]) + config(a)))
        start, last_hello, stop_sent, shown = time.time(), time.time(), None, None
        while True:
            now = time.time()
            if a.seconds and now - start >= a.seconds and stop_sent is None:
                link.write(encode(CMD_STOP))
                stop_sent = now
            if stop_sent is not None and now - stop_sent > 3:
                break  # the board never confirmed: give up
            if now - last_hello >= 2:
                link.write(encode(CMD_HELLO))  # keepalive, as the Flipper app does
                last_hello = now
            for ftype, pl in dec.feed(link.read()):
                if ftype in (EVT_REPORT, EVT_TEXT):
                    out["report"] = pl.decode(errors="replace")
                elif ftype == EVT_TDR and len(pl) == TDR.size:
                    out["tdr"] = parse_tdr(pl, a.feet)
                elif ftype == EVT_DONE and len(pl) == 2 and pl[0] == task:
                    out["result"] = RESULTS[pl[1]] if pl[1] < 4 else str(pl[1])
                else:
                    continue
                text = show_tdr(out["tdr"], unit) if out["tdr"] else out["report"]
                if tty and text != shown:
                    print("\033[H\033[J" + text, flush=True)
                    shown = text
                elif a.follow and text != shown:
                    print(f"--- {time.time() - start:6.1f} s\n{text}", flush=True)
                    shown = text
            if out["result"] is not None:
                break
    except KeyboardInterrupt:
        link.write(encode(CMD_STOP))
        out["result"] = "stopped"
    finally:
        link.close()

    if a.json:
        print(json.dumps(out, indent=2))
    elif not tty and not a.follow:
        print(show_tdr(out["tdr"], unit) if out["tdr"] else out["report"])
    if not a.json:
        print(f"[{out['result'] or 'no result'}]")
    return 1 if out["result"] == "fail" else 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("--port", help="serial port (USB-serial adapter or the board's USB)")
    src.add_argument("--sim", action="store_true", help="simulated board (tests/build/sim_board)")
    ap.add_argument("--module", default="copper", choices=["copper", "multigig", "optical", "none"],
                    help="module in the simulated board (default copper 1G; multigig: AQR113C)")
    ap.add_argument("--peer", action="store_true",
                    help="simulated board: a Nuts remote peer at the far end of the cable (loss test)")
    ap.add_argument("test", choices=["hello"] + list(TASKS))
    ap.add_argument("--seconds", type=float, help="stop a continuous test (link, ping, sniffer...) after this")
    ap.add_argument("--json", action="store_true", help="print the result as JSON")
    ap.add_argument("--follow", action="store_true", help="print every new report, not just the last")
    ap.add_argument("--static", metavar="IP/PREFIX", help="static address instead of DHCP, e.g. 10.0.0.5/24")
    ap.add_argument("--gw", default="192.168.1.1")
    ap.add_argument("--dns", default="1.1.1.1")
    ap.add_argument("--vlan", type=int, default=0, choices=range(0, 4095), metavar="0..4094",
                    help="802.1Q tag of ip, ping, dns and extip (default 0: untagged)")
    ap.add_argument("--target", default="gw", help="ping: gw, dns or an address (default gw)")
    ap.add_argument("--nvp", type=int, default=66, help="cable velocity factor for TDR, percent")
    ap.add_argument("--feet", action="store_true", help="TDR distances in feet")
    ap.add_argument("--ber-speed", default="auto", choices=list(SPD),
                    help="BER and loss test speed (the loss test goes up to 1G)")
    ap.add_argument("--ber-time", type=int, default=10, help="BER and loss test length, seconds")
    ap.add_argument("--blink-ms", type=int, default=3500, help="port blinker: time up and down")
    return run(ap.parse_args(argv))


if __name__ == "__main__":
    sys.exit(main())
