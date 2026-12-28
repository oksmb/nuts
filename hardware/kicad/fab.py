#!/usr/bin/env python3
"""
Fabrication outputs for JLCPCB from nuts.kicad_pcb, into hardware/fab/:

  nuts-gerbers.zip         Gerbers (4 copper layers, mask, paste, silkscreen, outline) and
                           Excellon drill files (plated and non-plated separately): upload
                           this for the bare board
  nuts-bom-jlc.csv         assembly BOM in JLC's columns (Comment, Designator, Footprint,
                           LCSC Part #), grouped; LCSC numbers where docs/bom.csv has them
  nuts-cpl-jlc.csv         placement file in JLC's columns (Designator, Mid X, Mid Y, Layer,
                           Rotation)
  nuts-assembly-top.pdf    assembly drawings: outline, fabrication layer (references of
  nuts-assembly-bottom.pdf every part), courtyards

Test pads, the SWD pads (bare copper), the mounting holes and the Flipper header J2 (two
headers on one footprint, hand-soldered) are left out of the BOM and the placement file; J1
is its SMT connector (the cage is fitted by hand after reflow).

  python3 fab.py
"""
import csv
import os
import re
import shutil
import subprocess
import tempfile
import zipfile

import pcbnew
if hasattr(pcbnew, "SwigPyIterator") and not hasattr(pcbnew.SwigPyIterator, "next"):
    pcbnew.SwigPyIterator.next = pcbnew.SwigPyIterator.__next__

HERE = os.path.dirname(os.path.abspath(__file__))
PCB = os.path.join(HERE, "nuts.kicad_pcb")
OUT = os.path.join(HERE, "..", "fab")
BOM_DOC = os.path.join(HERE, "..", "..", "docs", "bom.csv")
LAYERS = "F.Cu,In1.Cu,In2.Cu,B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts"
NOT_ASSEMBLED = re.compile(r"^(TP\d+|J3|H\d+|J2)$")   # J2: two headers on one footprint, hand-soldered
DOC_ROW = {"J1": "J1a"}   # J1: the SMT connector is placed; its cage is fitted by hand after reflow
# D1-D5 keep the validated WS2812B-2020 pads (rot 180 deg) on the PCB, but assemble Wurth
# 1312020030000 (LCSC C23582654, Economic PCBA / MSL 3). In JLCPCB's 0 deg orientation for
# C23582654, Pin 1 (DOUT, white dot) is Bottom-Left, Pin 2 (VDD) Top-Left, Pin 3 (DIN) Top-Right,
# Pin 4 (VSS) Bottom-Right; rotating +90 deg CCW aligns all four corners with the board's pads
# (DOUT Bottom-Right, VDD Bottom-Left, DIN Top-Left, GND Top-Right).
CPL_ROT_OVERRIDE = {f"D{i}": 90.0 for i in range(1, 6)}
# KiCad's USB_C_Receptacle_HRO_TYPE-C-31-M-12 footprint origin sits 1.394 mm left of
# JLCPCB/EasyEDA's C165948 pick-and-place centroid (verified against C165948 NPTH pegs
# and front/rear shell legs). Shift J4 Mid X by +1.394 mm in the CPL.
CPL_XY_OFFSET = {"J4": (1.394, 0.0)}


def cli(*args):
    subprocess.run(["kicad-cli", "pcb", "export"] + list(args) + [PCB], check=True, capture_output=True)


def expand(refs):
    """'C26-C38' -> C26..C38; 'R5, R6' -> R5, R6."""
    out = []
    for part in re.split(r"[ ,;]+", refs.strip()):
        m = re.match(r"^([A-Z]+)(\d+)-(?:[A-Z]+)?(\d+)$", part)
        if m:
            out += [f"{m.group(1)}{n}" for n in range(int(m.group(2)), int(m.group(3)) + 1)]
        elif part:
            out.append(part)
    return out


def bom_doc():
    rows = {}
    with open(BOM_DOC, newline="") as fh:
        for r in csv.DictReader(fh):
            for ref in expand(r["Ref"]):
                rows[ref] = r
    return rows


def main():
    os.makedirs(OUT, exist_ok=True)
    tmp = tempfile.mkdtemp()
    # bare board
    cli("gerbers", "-o", tmp + "/", "-l", LAYERS, "--subtract-soldermask")
    cli("drill", "-o", tmp + "/", "--format", "excellon", "--excellon-separate-th", "--excellon-units", "mm")
    zpath = os.path.join(OUT, "nuts-gerbers.zip")
    with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED) as z:
        for name in sorted(os.listdir(tmp)):
            z.write(os.path.join(tmp, name), name)
    files = sorted(os.listdir(tmp))
    # assembly
    doc = bom_doc()
    board = pcbnew.LoadBoard(PCB)
    groups, cpl = {}, []
    key = lambda r: (re.match(r"[A-Z]+", r).group(0), int(re.search(r"\d+", r).group(0)))  # noqa: E731
    # by reference, so a shared line's comment comes from its first part, run after run
    for fp in sorted(board.GetFootprints(), key=lambda f: key(f.GetReference())):
        ref = fp.GetReference()
        if NOT_ASSEMBLED.match(ref) or fp.GetAttributes() & (pcbnew.FP_EXCLUDE_FROM_BOM | pcbnew.FP_DNP):
            continue
        d = doc.get(DOC_ROW.get(ref, ref), {})
        lcsc = (re.search(r"LCSC (C\d+)", d.get("Notes", "")) or [None, ""])[1]
        mpn = d.get("MPN", "")
        comment = mpn if mpn and mpn != "generic" else " ".join(x for x in (d.get("Value", ""), d.get("Package", "")) if x)
        comment = comment or fp.GetValue()
        foot = fp.GetFPID().GetLibItemName().wx_str()
        key_ = (lcsc, foot) if lcsc else (comment, foot)       # one line per LCSC part
        g = groups.setdefault(key_, [comment, foot, lcsc, []])
        g[3].append(ref)
        p = fp.GetPosition()
        dx, dy = CPL_XY_OFFSET.get(ref, (0.0, 0.0))
        rot = CPL_ROT_OVERRIDE.get(ref, fp.GetOrientationDegrees() % 360)
        cpl.append((ref, pcbnew.ToMM(p.x) + dx, -pcbnew.ToMM(p.y) + dy, "Bottom" if fp.IsFlipped() else "Top",
                    rot))
    with open(os.path.join(OUT, "nuts-bom-jlc.csv"), "w", newline="") as fh:
        w = csv.writer(fh)
        w.writerow(["Comment", "Designator", "Footprint", "LCSC Part #"])
        for comment, foot, lcsc, refs in sorted(groups.values(), key=lambda g: key(sorted(g[3], key=key)[0])):
            w.writerow([comment, ",".join(sorted(refs, key=key)), foot, lcsc])
    # positions relative to the board's lower-left corner, y up (JLC's convention)
    bb = board.GetBoardEdgesBoundingBox()
    x0, y0 = pcbnew.ToMM(bb.GetX()), -pcbnew.ToMM(bb.GetBottom())
    with open(os.path.join(OUT, "nuts-cpl-jlc.csv"), "w", newline="") as fh:
        w = csv.writer(fh)
        w.writerow(["Designator", "Mid X", "Mid Y", "Layer", "Rotation"])
        for ref, x, y, side, rot in sorted(cpl, key=lambda c: key(c[0])):
            w.writerow([ref, f"{x - x0:.3f}mm", f"{y - y0:.3f}mm", side, f"{rot:.1f}"])
    cli("pdf", "-o", os.path.join(OUT, "nuts-assembly-top.pdf"), "-l", "Edge.Cuts,F.Fab,F.Courtyard",
        "--ibt", "--sp")
    cli("pdf", "-o", os.path.join(OUT, "nuts-assembly-bottom.pdf"), "-l", "Edge.Cuts,B.Fab,B.Courtyard",
        "--mirror", "--ibt", "--sp")
    shutil.rmtree(tmp)
    print(f"wrote {OUT}: {len(files)} Gerber/drill files zipped, BOM {len(groups)} lines "
          f"({sum(len(g[3]) for g in groups.values())} parts, {sum(1 for g in groups.values() if g[2])} with LCSC numbers), "
          f"CPL {len(cpl)} parts, assembly drawings")


if __name__ == "__main__":
    main()
