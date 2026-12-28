#!/usr/bin/env python3
"""
Build nuts.kicad_pcb from the schematic with KiCad's own Python API.

  - parts and nets come from the schematic's netlist (kicad-cli export), so
    the board can never disagree with the schematic; each footprint is linked
    to its symbol, so KiCad's "Update PCB from Schematic" keeps working
  - outline: the Flipper "External module (B9)" bottom edge (header row,
    shoulders and centre notch) on a wide, low board: the SFP cage lies
    across it with its mouth on the right edge, USB-C on the left edge
  - stack-up, design rules and net classes for JLCPCB 4-layer, on its standard stack-up
    (JLC04161H-7628: Economic assembly takes no other), see docs/HARDWARE.md 5
  - placement, planes and routing are in layout5.py (Rev C), using shared
    drawing helpers from layout.py

Run:  python3 gen_pcb.py   (then drc.py)
"""
import os
import importlib
import re
import subprocess
import sys
import tempfile

import pcbnew
if hasattr(pcbnew, "SwigPyIterator") and not hasattr(pcbnew.SwigPyIterator, "next"):
    pcbnew.SwigPyIterator.next = pcbnew.SwigPyIterator.__next__

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from netcheck import read_netlist  # noqa: E402

FP_SYS = "/usr/share/kicad/footprints"
OUT = os.path.join(HERE, "nuts.kicad_pcb")

# ---------------------------------------------------------------------------
# Board outline (mm, x right, y down, origin = top-left corner of the board)
# ---------------------------------------------------------------------------
W = 90.0             # wider than Flipper's 67.34 module outline: the extra goes on the left
H = 30.0             # cage (16.25) across the top, a 7 mm strip, then the header row
STEP = 2.6           # shoulder / notch height on the Flipper edge
PIN_ROW = H - 3.84   # header pin row, 3.84 above the lowest edge
PIN1_X = 8.58        # pin 1 from the left edge (cage over the header's left half); pin 18 23 mm from the right edge
FOOT = (PIN1_X - 1.47, PIN1_X + 58.42 + 1.45)            # the board's lowest edge (drawing B9)
NOTCH = (PIN1_X + 17.78 + 1.45, PIN1_X + 35.56 - 1.47)   # gap between the two header groups
R_TOP = 1.0          # top corner radius
ORIGIN = (40.0, 40.0)  # where the board sits on KiCad's page


def mm(x, y):
    return pcbnew.VECTOR2I(pcbnew.FromMM(ORIGIN[0] + x), pcbnew.FromMM(ORIGIN[1] + y))


def outline(board):
    pts = [(0, H - STEP), (FOOT[0], H - STEP), (FOOT[0], H), (NOTCH[0], H), (NOTCH[0], H - STEP),
           (NOTCH[1], H - STEP), (NOTCH[1], H), (FOOT[1], H), (FOOT[1], H - STEP), (W, H - STEP),
           (W, R_TOP)]
    segs = list(zip(pts, pts[1:])) + [((W - R_TOP, 0), (R_TOP, 0)), ((0, R_TOP), (0, H - STEP))]
    for a, b in segs:
        s = pcbnew.PCB_SHAPE(board, pcbnew.SHAPE_T_SEGMENT)
        s.SetStart(mm(*a))
        s.SetEnd(mm(*b))
        s.SetLayer(pcbnew.Edge_Cuts)
        s.SetWidth(pcbnew.FromMM(0.05))
        board.Add(s)
    for c, st in (((W - R_TOP, R_TOP), (W, R_TOP)), ((R_TOP, R_TOP), (R_TOP, 0))):
        a = pcbnew.PCB_SHAPE(board, pcbnew.SHAPE_T_ARC)
        a.SetCenter(mm(*c))
        a.SetStart(mm(*st))
        a.SetArcAngleAndEnd(pcbnew.EDA_ANGLE(-90, pcbnew.DEGREES_T), True)
        a.SetLayer(pcbnew.Edge_Cuts)
        a.SetWidth(pcbnew.FromMM(0.05))
        board.Add(a)


# ---------------------------------------------------------------------------
# Netlist
# ---------------------------------------------------------------------------
def netlist():
    from kischgen import find, first, parse
    tmp = tempfile.mkdtemp()
    path = os.path.join(tmp, "nuts.net")
    r = subprocess.run(["kicad-cli", "sch", "export", "netlist", "-o", path, os.path.join(HERE, "nuts.kicad_sch")],
                       capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    nets, comps = read_netlist(path)
    tree = parse(open(path, encoding="utf-8").read())
    paths, fields = {}, {}
    comps_node = first(tree, "components")
    if comps_node:
        for comp in find(comps_node, "comp"):
            ref = first(comp, "ref")
            sp = first(comp, "sheetpath")
            ts = first(comp, "tstamps")
            if ref and sp and ts:
                sp_ts = first(sp, "tstamps")
                paths[str(ref[1])] = (str(sp_ts[1]) if sp_ts else "/") + str(ts[1])
            if ref:
                fmap = {}
                ds = first(comp, "description")
                if ds and len(ds) > 1:
                    fmap["Description"] = str(ds[1])
                fnode = first(comp, "fields")
                if fnode:
                    for fld in find(fnode, "field"):
                        nm = first(fld, "name")
                        if nm and len(nm) > 1:
                            val = str(fld[2]) if len(fld) > 2 else ""
                            fmap[str(nm[1])] = val
                fields[str(ref[1])] = fmap
    return nets, comps, paths, fields


def load_fp(fpid):
    lib, name = fpid.split(":", 1)
    d = os.path.join(HERE, "nuts.pretty") if lib == "nuts" else os.path.join(FP_SYS, lib + ".pretty")
    fp = pcbnew.FootprintLoad(d, name)
    assert fp is not None, fpid
    fp.SetFPID(pcbnew.LIB_ID(lib, name))
    return fp


def build():
    layout = importlib.import_module(LAYOUT)
    board = pcbnew.CreateEmptyBoard() if hasattr(pcbnew, "CreateEmptyBoard") else pcbnew.BOARD()
    board.SetCopperLayerCount(4)
    tb = board.GetTitleBlock()       # carried into the Gerber job file and the fab drawings
    tb.SetTitle("Nuts")
    tb.SetRevision(REVISION)
    outline(board)
    nets, comps, paths, fields = netlist()
    netinfo = {}
    for name in sorted(nets):   # including KiCad's "unconnected-(...)" single-pin nets
        ni = pcbnew.NETINFO_ITEM(board, name)
        board.Add(ni)
        netinfo[name] = ni
    pin_net = {}
    for name, nodes in nets.items():
        for ref, pin in nodes:
            pin_net[(ref, pin)] = name
    fps = {}
    for ref in sorted(comps, key=lambda r: (re.sub(r"\d", "", r), int(re.sub(r"\D", "", r) or 0))):
        value, fpid = comps[ref]
        fp = load_fp(fpid)
        fp.SetReference(ref)
        fp.SetValue(value)
        if hasattr(fp, "SetField"):
            for k, v in fields.get(ref, {}).items():
                if k not in ("Footprint", "Reference", "Value"):
                    fp.SetField(k, v)
                    if hasattr(fp, "GetField"):
                        fobj = fp.GetField(k)
                        if fobj:
                            fobj.SetVisible(False)
        fp.SetPath(pcbnew.KIID_PATH(paths[ref]))
        board.Add(fp)
        for pad in fp.Pads():
            n = pin_net.get((ref, pad.GetNumber()))
            if n in netinfo:
                pad.SetNet(netinfo[n])
        fps[ref] = fp
    layout.place(board, fps, mm)
    pcbnew.SaveBoard(OUT, board)
    project_rules()
    # second pass in a fresh process: KiCad caches the project it saved above, and the
    # board must load the net classes and rules just written
    r = subprocess.run([sys.executable, os.path.abspath(__file__), "--finish"], capture_output=True, text=True)
    sys.stdout.write(r.stdout)
    assert r.returncode == 0, r.stderr


def finish():
    layout = importlib.import_module(LAYOUT)
    board = pcbnew.LoadBoard(OUT)
    assert board.GetDesignSettings().m_NetSettings.HasNetclass("SGMII"), "project rules not loaded"
    fps = {fp.GetReference(): fp for fp in board.GetFootprints()}
    netinfo = {n.GetNetname(): n for n in board.GetNetsByName().values() if n.GetNetname()}
    if not layout.PLACEMENT_ONLY:
        layout.route(board, fps, netinfo, mm)
        layout.fanout(board, fps, netinfo, mm)
        layout.zones(board, netinfo, mm)
    board.BuildConnectivity()
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(OUT, board)
    post_process(OUT)
    print(f"wrote {os.path.basename(OUT)}: {len(fps)} footprints, {len(netinfo)} nets")


# ---------------------------------------------------------------------------
# Design rules (JLCPCB 4-layer standard process) and net classes
# ---------------------------------------------------------------------------
LAYOUT = "layout5"                  # Rev C, clean direct-coordinate cage-right layout
REVISION = "C"
RULES = {
    "min_clearance": 0.15,            # JLC 4-6 layer: 0.09 mm (3.5 mil); Rev C keeps margin
    "min_track_width": 0.11,          # JLC 4-6 layer minimum is 0.09; drawn tracks are >= 0.15,
                                      # a few autorouter necks stay at 0.11-0.13 (autoroute.py widen)
    "min_connection": 0.11,
    "min_via_diameter": 0.45,         # JLC multilayer: 0.45 mm pad
    "min_through_hole_diameter": 0.3,  # JLC charges extra for any hole under 0.3 mm
    "min_via_annular_width": 0.1,
    "min_hole_clearance": 0.2,
    "min_hole_to_hole": 0.25,
    "min_copper_edge_clearance": 0.3,
    "min_silk_clearance": 0.0,
    "min_text_height": 0.8,
    "min_text_thickness": 0.15,
}
# name: clearance, track, via diameter, via drill, patterns
CLASSES = [
    ("Default", 0.15, 0.15, 0.6, 0.3, []),
    # 1.25 Gbit/s serial pairs: 0.15 mm lines, as routed (0.35-0.65 mm gaps) 138-147 ohm
    # differential on the standard stack-up (impedance.py; 100-103 on 3313), harmless over
    # 13 mm at 1.25 Gb/s (si_check.py)
    # class clearance 0.3 (2W from other copper, visible to the autorouter); the custom
    # rules allow 0.15 between the two lines of a pair and to pads at the fan-out
    ("SGMII", 0.3, 0.15, 0.6, 0.3, ["SFP_RD_*", "SFP_TD_*"]),
    # RGMII and the 125 MHz clocks: 0.18 mm, 70 ohm on the standard stack-up (47 on 3313);
    # 50 ohm would take 0.35 mm, too wide for the 0.4 mm-pitch fan-outs (si_check.py)
    ("RGMII", 0.15, 0.18, 0.6, 0.3, ["RGMII_*", "*U1_TXC", "*U2_RXC"]),
    ("Power", 0.15, 0.4, 0.6, 0.3, ["+5V", "FZ_5V", "+3V3", "SFP_3V3", "*SFP_VCC?", "*BUCK_SW", "GND", "*VDDA"]),
    ("PHYrail", 0.15, 0.3, 0.6, 0.3, ["*PHY_1V1", "*PHY_LX"]),
    ("Chassis", 0.3, 0.3, 0.6, 0.3, ["*CHASSIS"]),
]
DRU = """(version 1)
# Custom rules for the Nuts board; the base numbers are in nuts.kicad_pro.
(rule "serial pairs: within the pairs"
  (condition "A.NetClass == 'SGMII' && B.NetClass == 'SGMII'")
  (constraint clearance (min 0.15mm)))
(rule "serial pairs: at pads"
  (condition "A.NetClass == 'SGMII' && (A.Type == 'Pad' || B.Type == 'Pad')")
  (constraint clearance (min 0.15mm)))
(rule "serial pairs: length"
  (condition "A.NetClass == 'SGMII'")
  (constraint length (max 30mm)))
# 1 UI at 1.25 Gbit/s = 800 ps, about 120 mm of trace: 1 mm of skew is under 1 % of a UI
(rule "RX pair skew"
  (condition "A.inDiffPair('SFP_RD')")
  (constraint skew (max 1mm)))
(rule "TX pair skew"
  (condition "A.inDiffPair('SFP_TD')")
  (constraint skew (max 1mm)))
# RGMII: 6.7 ps/mm on this stack-up. The transmitter may skew data against clock by
# +-500 ps (RGMII 2.0); 15 mm of mismatch (100 ps) spends a fifth of that.
(rule "RGMII: length"
  (condition "A.NetClass == 'RGMII'")
  (constraint length (max 50mm)))
(rule "RGMII TX group match"
  (condition "A.NetName == 'RGMII_TXD0' || A.NetName == 'RGMII_TXD1' || A.NetName == 'RGMII_TXD2' || A.NetName == 'RGMII_TXD3' || A.NetName == 'RGMII_TXCTL'")
  (constraint skew (max 15mm)))
(rule "RGMII RX group match"
  (condition "A.NetName == 'RGMII_RXD0' || A.NetName == 'RGMII_RXD1' || A.NetName == 'RGMII_RXD2' || A.NetName == 'RGMII_RXD3' || A.NetName == 'RGMII_RXCTL'")
  (constraint skew (max 15mm)))
(rule "chassis isolation"
  (condition "A.NetName == '/SFP port/CHASSIS' && B.NetName != '/SFP port/CHASSIS'")
  (constraint clearance (min 0.3mm)))
# Planes stop 0.5 mm from the board edge (pads and tracks keep 0.3 mm): room for the
# V-cut where JLC attaches its assembly rails
(rule "planes: board edge"
  (condition "A.Type == 'Zone'")
  (constraint edge_clearance (min 0.5mm)))
# Tracks and vias stay 0.8 mm from the edge, clear of the panel rails and the header tabs
(rule "tracks and vias: board edge"
  (condition "A.Type == 'Track' || A.Type == 'Via'")
  (constraint edge_clearance (min 0.8mm)))
"""


def project_rules():
    import json
    path = os.path.join(HERE, "nuts.kicad_pro")
    pro = json.load(open(path))
    ds = pro["board"]["design_settings"]
    ds["rules"].update(RULES)
    tpl = pro["net_settings"]["classes"][0]
    classes, patterns = [], []
    for i, (name, clr, tw, vd, vdr, pats) in enumerate(CLASSES):
        c = dict(tpl)
        c.update(name=name, clearance=clr, track_width=tw, via_diameter=vd, via_drill=vdr,
                 diff_pair_width=0.15, diff_pair_gap=0.15, diff_pair_via_gap=0.3,
                 priority=2147483647 if name == "Default" else i)
        classes.append(c)
        patterns += [{"netclass": name, "pattern": p} for p in pats]
    pro["net_settings"]["classes"] = classes
    pro["net_settings"]["netclass_patterns"] = patterns
    # track and via sizes offered in KiCad's toolbar
    ds["track_widths"] = [0.0, 0.15, 0.18, 0.2, 0.3, 0.4, 0.6]
    ds["via_dimensions"] = [{"diameter": 0.0, "drill": 0.0}, {"diameter": 0.5, "drill": 0.3},
                            {"diameter": 0.6, "drill": 0.3}]
    json.dump(pro, open(path, "w"), indent=2)
    open(os.path.join(HERE, "nuts.kicad_dru"), "w").write(DRU)


# ---------------------------------------------------------------------------
# Stack-up (JLCPCB JLC04161H-7628, its standard 1.6 mm 4-layer): written into the file directly
# ---------------------------------------------------------------------------
STACKUP = """\t\t(stackup
\t\t\t(layer "F.SilkS" (type "Top Silk Screen"))
\t\t\t(layer "F.Paste" (type "Top Solder Paste"))
\t\t\t(layer "F.Mask" (type "Top Solder Mask") (thickness 0.01))
\t\t\t(layer "F.Cu" (type "copper") (thickness 0.035))
\t\t\t(layer "dielectric 1" (type "prepreg") (thickness 0.2104) (material "7628") (epsilon_r 4.4) (loss_tangent 0.02))
\t\t\t(layer "In1.Cu" (type "copper") (thickness 0.0152))
\t\t\t(layer "dielectric 2" (type "core") (thickness 1.065) (material "FR4") (epsilon_r 4.6) (loss_tangent 0.02))
\t\t\t(layer "In2.Cu" (type "copper") (thickness 0.0152))
\t\t\t(layer "dielectric 3" (type "prepreg") (thickness 0.2104) (material "7628") (epsilon_r 4.4) (loss_tangent 0.02))
\t\t\t(layer "B.Cu" (type "copper") (thickness 0.035))
\t\t\t(layer "B.Mask" (type "Bottom Solder Mask") (thickness 0.01))
\t\t\t(layer "B.Paste" (type "Bottom Solder Paste"))
\t\t\t(layer "B.SilkS" (type "Bottom Silk Screen"))
\t\t\t(copper_finish "ENIG")
\t\t\t(dielectric_constraints no)
\t\t)
"""


def post_process(path):
    t = open(path, encoding="utf-8").read()
    t = re.sub(r"\t\t\(stackup\n.*?\n\t\t\)\n", "", t, flags=re.S)
    t = t.replace("\t(setup\n", "\t(setup\n" + STACKUP, 1)
    t = re.sub(r'\(layer "In1\.Cu" \(type "copper"\) \(thickness [\d.]+\)\)', '(layer "In1.Cu" (type "copper") (thickness 0.0152))', t)
    # names of the inner layers, as they show in KiCad
    t = t.replace('(4 "In1.Cu" signal)', '(4 "In1.Cu" power "GND")').replace('(6 "In2.Cu" signal)', '(6 "In2.Cu" power "PWR")')
    open(path, "w", encoding="utf-8").write(t)


if __name__ == "__main__":
    finish() if "--finish" in sys.argv else build()
