#!/usr/bin/env python3
"""tools/nuts_cli.py end to end against the simulated board (build/sim_board)."""
import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))
import nuts_cli  # noqa: E402

checks = fails = 0


def check(cond, what):
    global checks, fails
    checks += 1
    if not cond:
        fails += 1
        print("FAIL:", what)


TOOL = os.path.join(HERE, "..", "tools", "nuts_cli.py")


def run(args):
    p = subprocess.run([sys.executable, TOOL, "--sim", *args], capture_output=True, text=True, timeout=120)
    return p.returncode, p.stdout


# every run has a simulated board of its own, which takes real time: start them all at once
class Runs(dict):
    def __missing__(self, args):
        self[args] = POOL.submit(run, args)
        return self[args]


POOL = ThreadPoolExecutor(8)
RUNS = Runs()


def cli(*args):
    return RUNS[args].result()


def ahead():
    import re
    import ast
    src = open(__file__).read()
    for m in re.finditer(r"= cli(\(.*?\))(?:  #.*)?$", src, re.M):
        a = ast.literal_eval(m.group(1))
        RUNS[a if isinstance(a, tuple) else (a,)]


ahead()

# framing: same CRC and escaping as nuts_proto.c
check(nuts_cli.crc16(b"123456789") == 0x29B1, "CRC-16/CCITT-FALSE check value")
frame = nuts_cli.encode(0x82, bytes([0xC0, 0xDB, 0x41]))
check(frame[0] == 0xC0 and frame[-1] == 0xC0 and frame.count(0xC0) == 2, "escaped END inside a frame")
got = list(nuts_cli.Decoder().feed(b"\x00\x13" + frame + frame[:-3] + b"\xc0" + frame))
check(got == [(0x82, b"\xc0\xdb\x41")] * 2, "decoder: two good frames, damaged one dropped")
check(nuts_cli.CONFIG.size + nuts_cli.CONFIG_REST.size == 37 and nuts_cli.TDR.size == 317, "struct sizes match nuts_proto.h")

code, out = cli("hello")
check(code == 0 and "firmware 1.0.6" in out, "hello")

code, out = cli("selftest", "--json")
r = json.loads(out)
check(code == 0 and r["result"] == "pass" and "FCLF8521P2BTL" in r["report"], "self test")

code, out = cli("tdr", "--json")
r = json.loads(out)
check(code == 1 and r["result"] == "fail", "TDR finds the short")
check(r["tdr"]["pairs"][2]["status"] == "short" and r["tdr"]["pairs"][2]["distance"] == 3.3, "TDR short at 3.3 m")
code, out = cli("tdr", "--feet")
check("short at 10.8 ft" in out, "TDR in feet")

code, out = cli("--module", "optical", "ip", "--json")
r = json.loads(out)
check(code == 0 and "IP: 192.168.7.50/24" in r["report"], "DHCP through the optical path")

code, out = cli("ping", "--seconds", "7")  # the module gets 4 s to settle after power-up
check(code == 0 and "0% loss" in out and "[stopped]" in out, "ping until stopped")

code, out = cli("dns")
check(code == 0 and "example.com" in out, "DNS lookup")
code, out = cli("--vlan", "20", "ip")
check(code == 1 and "No DHCP answer" in out, "the simulated network has no VLAN 20")

code, out = cli("--module", "none", "link")
check("No module" in out, "empty cage")

code, out = cli("--module", "multigig", "sfp", "--json")
r = json.loads(out)
check(code == 0 and "PHY: AQR113C" in r["report"] and "RollBall" in r["report"], "multi-gig module identified")

code, out = cli("--module", "multigig", "tdr")
check(code == 1 and "shorted to 7,8 at 8.6 m" in out and "pair 3,6: ok, length 6.0 m (amplitude +0)" in out, "multi-gig TDR")

code, out = cli("--peer", "loss", "--ber-time", "2", "--json")
r = json.loads(out)
check(code == 0 and r["result"] == "pass" and "Lost out: 0" in r["report"], "loss test through a remote peer")
code, out = cli("loss", "--ber-time", "2")
check(code == 1 and "No answer from a nuts" in out, "loss test: nobody at the far end")

print(f"test_cli: {checks} checks, {fails} failed")
sys.exit(1 if fails else 0)
