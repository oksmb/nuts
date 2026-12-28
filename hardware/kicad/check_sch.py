#!/usr/bin/env python3
"""
Check the generated schematic with KiCad itself:

  1. ERC (kicad-cli sch erc), listing every violation
  2. the exported netlist against the connection list in nets.json
     (written by gen_sch.py): every intended net is one KiCad net with
     exactly those pins, every other pin is unconnected
  3. every footprint exists in KiCad's or the project's library
  4. the parts against docs/bom.csv
  5. U1/U2 pin names in the symbols against the pin tables in
     docs/HARDWARE.md 4.2/4.3 (U1 uses KiCad's stock CH32V307 symbol, an
     independent source for its pin numbers)
"""
import csv
import json
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from netcheck import read_netlist  # noqa: E402

FP_DIRS = ["/usr/share/kicad/footprints", os.path.join(HERE)]


def run(*args):
    return subprocess.run(args, capture_output=True, text=True)


def norm(name):
    """Pin name as both documents can write it."""
    name = name.replace("\u2212", "-").replace("~{", "").replace("}", "").replace("n", "N") \
        if name.endswith("n") else name.replace("\u2212", "-").replace("~{", "").replace("}", "")
    name = re.sub(r"^N(RST|RESET)$", r"\1", name)
    name = re.sub(r"^(RST|RESET)N$", r"\1", name)
    name = name.split("/")[0].upper()
    return {"PA13": "SWDIO", "PA14": "SWCLK"}.get(name, name)  # stock symbol names these by function


def expand(name, count):
    """'TXD[0..3]' -> TXD[0]..TXD[3]; 'AVDD18 (x4), AVDDC18' -> list."""
    if name.startswith("MDIN/MDIP"):
        return None  # pair order not spelled out in the table; all unconnected
    m = re.match(r"(.*)\[(\d)\.\.(\d)\]$", name)
    if m:
        return [f"{m.group(1)}[{i}]" for i in range(int(m.group(2)), int(m.group(3)) + 1)]
    parts = [re.sub(r"\s*\(\S+\)", "", p).strip() for p in name.split(",")]
    out = []
    for p, raw in zip(parts, name.split(",")):
        k = re.search(r"\((?:\u00d7|x)(\d)\)", raw)
        out += [p] * (int(k.group(1)) if k else 1)
    if len(out) == 1:
        out *= count
    return out if len(out) == count else None


def pin_tables():
    from kischgen import Library, pins_of
    lib = Library({"nuts": os.path.join(HERE, "nuts.kicad_sym")})
    syms = {"U1": pins_of(lib.get("MCU_WCH_RiscV:CH32V30xWxUx")), "U2": pins_of(lib.get("nuts:YT8531SH"))}
    text = open(os.path.join(HERE, "..", "..", "docs", "HARDWARE.md"), encoding="utf-8").read()
    sec = {"U1": text.split("### 4.2")[1].split("### 4.3")[0], "U2": text.split("### 4.3")[1].split("### 4.4")[0]}
    n, bad = 0, []
    for ref, body in sec.items():
        for line in body.splitlines():
            cells = [c.strip() for c in line.strip().strip("|").split("|")]
            if len(cells) < 2 or not re.match(r"^\d+(, \d+)*$", cells[0]):
                continue
            nums = cells[0].split(", ")
            names = expand(cells[1], len(nums))
            if names is None:
                continue
            for num, nm in zip(nums, names):
                n += 1
                got = syms[ref][num][4]
                if norm(got) != norm(nm):
                    bad.append((ref, num, nm, got))
            if ref == "U1":  # RGMII table: U2 pin and name in columns 5-6
                if len(cells) == 6 and re.match(r"^\d+$", cells[4]):
                    n += 1
                    got = syms["U2"][cells[4]][4]
                    want = re.sub(r"\s*\(.*", "", cells[5])
                    if norm(got) != norm(want):
                        bad.append(("U2", cells[4], want, got))
    return n, bad


def main():
    ok = True
    tmp = tempfile.mkdtemp()
    sch = os.path.join(HERE, "nuts.kicad_sch")

    # 1. ERC ------------------------------------------------------------------
    erc = os.path.join(tmp, "erc.json")
    run("kicad-cli", "sch", "erc", "--format", "json", "--severity-all", "-o", erc, sch)
    d = json.load(open(erc))
    viol = [(sh["path"], v) for sh in d["sheets"] for v in sh["violations"]]
    errors = [v for v in viol if v[1]["severity"] == "error"]
    print(f"ERC: {len(errors)} errors, {len(viol) - len(errors)} warnings")
    for path, v in viol:
        items = "; ".join(i["description"] for i in v["items"])
        print(f"   [{v['severity']}] {path} {v['type']}: {items}")
    ok &= not errors

    # 2. netlist --------------------------------------------------------------
    net = os.path.join(tmp, "nuts.net")
    r = run("kicad-cli", "sch", "export", "netlist", "-o", net, sch)
    assert r.returncode == 0, r.stderr
    nets, comps = read_netlist(net)
    spec = json.load(open(os.path.join(HERE, "nets.json")))
    where = {}
    for name, nodes in nets.items():
        for n in nodes:
            where[n] = name
    want = {}
    for ref, pins in spec.items():
        for pin, n in pins.items():
            want.setdefault(n, set()).add((ref, pin))
    problems = 0
    for n, nodes in sorted(want.items()):
        got = {where.get(x) for x in nodes}
        if len(got) != 1 or None in got:
            print(f"   NET {n}: split over {got}")
            problems += 1
            continue
        kn = got.pop()
        extra = {x for x in nets[kn] if x[0] in spec} - nodes
        if extra:
            print(f"   NET {n}: KiCad net {kn} also has {sorted(extra)}")
            problems += 1
        short = kn.split("/")[-1]
        if short != n:
            print(f"   NET {n}: named {kn} in KiCad")
            problems += 1
    for name, nodes in nets.items():
        listed = [x for x in nodes if x[0] in spec and x[1] in spec[x[0]]]
        unlisted = [x for x in nodes if x[0] in spec and x[1] not in spec[x[0]]]
        if unlisted and (listed or len(unlisted) > 1) and not name.startswith("unconnected"):
            # stacked pins of one symbol (e.g. NC) are fine if all unlisted and same ref
            if not (not listed and len({u[0] for u in unlisted}) == 1 and name.startswith("Net-(")):
                print(f"   KiCad net {name} connects unlisted pins {unlisted}")
                problems += 1
    missing = set(spec) - set(comps)
    extra = {c for c in comps if not c.startswith("#")} - set(spec)
    if missing or extra:
        print(f"   components missing {sorted(missing)} extra {sorted(extra)}")
        problems += 1
    print(f"Netlist: {len(want)} nets, {sum(len(v) for v in spec.values())} pin connections, {problems} problems")
    ok &= problems == 0

    # 3. footprints -----------------------------------------------------------
    bad = []
    for ref, (val, fp) in sorted(comps.items()):
        if ref.startswith("#"):
            continue
        if ":" not in fp:
            bad.append((ref, fp))
            continue
        lib, name = fp.split(":", 1)
        paths = [os.path.join(d, lib + ".pretty", name + ".kicad_mod") for d in FP_DIRS]
        if not any(os.path.exists(p) for p in paths):
            bad.append((ref, fp))
    print(f"Footprints: {len([c for c in comps if not c.startswith('#')])} checked, missing {bad}")
    ok &= not bad

    # 4. parts list -----------------------------------------------------------
    bom = set()
    for row in csv.DictReader(open(os.path.join(HERE, "..", "..", "docs", "bom.csv"))):
        ref = row["Ref"]
        m = re.match(r"([A-Z]+)(\d+)-[A-Z]*(\d+)$", ref)
        if m:
            for i in range(int(m.group(2)), int(m.group(3)) + 1):
                bom.add(f"{m.group(1)}{i}")
        elif ref != "PCB":
            bom.add(re.sub(r"[ab]$", "", ref))
    sch_refs = {c for c in comps if not c.startswith("#")}
    print(f"BOM: {len(bom)} references; only in BOM {sorted(bom - sch_refs)}; only in schematic {sorted(sch_refs - bom)}")
    ok &= bom == sch_refs

    # 5. pin numbers vs HARDWARE.md --------------------------------------------
    n_pins, bad = pin_tables()
    print(f"Pin tables: {n_pins} U1/U2 pin numbers compared with the symbols, mismatches {bad}")
    ok &= not bad

    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
