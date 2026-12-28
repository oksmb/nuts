#!/usr/bin/env python3
"""
Autoroute nuts.kicad_pcb with Freerouting, keeping the hand-routed (locked)
tracks, then pour the planes again.

  python3 autoroute.py [--passes N]

Needs Freerouting (app.freerouting:freerouting on Maven Central) and a Java
runtime it supports (2.x needs Java 25). Set FREEROUTING_JAR and JAVA, or
pass --jar / --java.

Steps: drop the outer-layer ground pours (the router would treat them as
obstacles), export Specctra DSN, run Freerouting headless, import the
session, restore the pours, refill all zones, save. Run drc.py afterwards.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

import pcbnew
if hasattr(pcbnew, "SwigPyIterator") and not hasattr(pcbnew.SwigPyIterator, "next"):
    pcbnew.SwigPyIterator.next = pcbnew.SwigPyIterator.__next__

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
PCB = os.path.join(HERE, "nuts.kicad_pcb")
HIDDEN = (
    "GND", "+3V3", "/MCU/VDDA", "/PHY bridge/PHY_1V1",
    "+5V", "FZ_5V", "/USB-C/VBUS", "/Power/BUCK_SW", "/Power/BUCK_FB", "/Power/U4_ILIM",
    "USB_DM", "USB_DP",
    "/MCU/MCU_XI", "/MCU/MCU_XO", "/PHY bridge/PHY_XTAL1", "/PHY bridge/PHY_XTAL2",
    "/PHY bridge/PHY_RBIAS", "/PHY bridge/PHY_LX",
    "SFP_3V3", "/SFP port/SFP_VCCR", "/SFP port/SFP_VCCT",
    "SFP_RS0", "SFP_RS1", "SFP_TX_DISABLE", "SFP_TX_FAULT", "SFP_MOD_ABS", "SFP_RX_LOS",
    "MCU_TX", "MCU_RX", "/Flipper header/FZ_TX", "/Flipper header/FZ_RX", "SFP_PWR_EN", "SFP_FAULT",
)   # 100% hand-routed nets (planes, power rails, clocks, crystals, SGMII/RGMII, SFP bus stay fixed)
EDGE_BAND = 0.88     # mm: matches DRU 0.8 mm copper-to-edge rule plus margin


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--jar", default=os.environ.get("FREEROUTING_JAR"))
    ap.add_argument("--java", default=os.environ.get("JAVA", "java"))
    ap.add_argument("--passes", type=int, default=100)
    ap.add_argument("--threads", type=int, default=0)
    ap.add_argument("--tries", type=int, default=6,
                    help="router strategies to try until KiCad's DRC reports no errors")
    a = ap.parse_args()
    pre = PCB + ".preroute"
    shutil.copy(PCB, pre)
    best = None
    for i, (sel, upd) in enumerate(STRATEGIES[:a.tries]):
        shutil.copy(pre, PCB)
        route_once(a, ["-is", sel, "-us", upd])
        errors, unconnected = drc_errors()
        print(f"try {i + 1} ({sel}/{upd}): {errors} DRC errors, {unconnected} unconnected")
        if best is None or (errors + unconnected) < best[0]:
            best = (errors + unconnected, i)
            shutil.copy(PCB, PCB + ".best")
        if errors + unconnected == 0:
            break
    shutil.copy(PCB + ".best", PCB)
    os.remove(PCB + ".best")
    os.remove(pre)
    print(f"kept try {best[1] + 1}")


STRATEGIES = [("prioritized", "greedy"), ("sequential", "greedy"), ("random", "greedy"),
              ("prioritized", "global"), ("random", "global"), ("random", "greedy")]


def drc_errors():
    import json
    out = os.path.join(tempfile.mkdtemp(), "drc.json")
    subprocess.run(["kicad-cli", "pcb", "drc", "--format", "json", "-o", out, PCB], capture_output=True, check=True)
    d = json.load(open(out))
    return (sum(1 for v in d["violations"] if v["severity"] == "error"), len(d.get("unconnected_items", [])))


def prune():
    """Hand escapes (a locked pad stub and its via) that the router reached another way are
    left dangling: take the dangling vias from KiCad's DRC, remove each with its stub if the
    stub's other end is on a pad of the net, refill, save."""
    import json
    import gen_pcb
    out = os.path.join(tempfile.mkdtemp(), "drc.json")
    subprocess.run(["kicad-cli", "pcb", "drc", "--format", "json", "-o", out, PCB], capture_output=True, check=True)
    spots = set()
    for v in json.load(open(out))["violations"]:
        if v["type"] == "via_dangling":
            p = v["items"][0]["pos"]
            spots.add((round(p["x"], 3), round(p["y"], 3)))
    board = pcbnew.LoadBoard(PCB)
    mm = lambda v: round(pcbnew.ToMM(v), 3)        # noqa: E731
    vias, tracks = [], []
    for t in board.GetTracks():
        if t.GetClass() == "PCB_VIA":
            p = t.GetPosition()
            if (mm(p.x), mm(p.y)) in spots and t.GetNetname() not in HIDDEN:
                vias.append(t)
        else:
            tracks.append(t)
    gone = []
    for v in vias:
        p = v.GetPosition()
        at = [t for t in tracks if t.GetNetCode() == v.GetNetCode() and (
              abs(t.GetStart().x - p.x) <= 5000 and abs(t.GetStart().y - p.y) <= 5000 or
              abs(t.GetEnd().x - p.x) <= 5000 and abs(t.GetEnd().y - p.y) <= 5000)]
        if len(at) > 1 and len({t.GetLayer() for t in at}) == 1:
            gone += [v, None]                # a junction on one layer: the drill is not needed
            continue
        if len(at) != 1:
            continue
        s, e = at[0].GetStart(), at[0].GetEnd()
        other = e if (abs(s.x - p.x) <= 5000 and abs(s.y - p.y) <= 5000) else s
        if any(pd.GetNetCode() == v.GetNetCode() and pd.HitTest(other) for pd in board.GetPads()):
            gone += [v, at[0]]
    for it in gone:
        if it is not None:
            board.Remove(it)
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(PCB, board)
    gen_pcb.post_process(PCB)
    print(f"\n@pruned {len(gone) // 2} unused escape vias")
    sys.stdout.flush()


def repair():
    """Plane vias that end up a few um inside a clearance (the router's necks are widened to
    the fab minimum afterwards): move each away from the offending track by the shortfall,
    taking the ends of its own stub along."""
    import json
    import math
    import gen_pcb
    out = os.path.join(tempfile.mkdtemp(), "drc.json")
    subprocess.run(["kicad-cli", "pcb", "drc", "--format", "json", "-o", out, PCB], capture_output=True, check=True)
    fixes = []
    for v in json.load(open(out))["violations"]:
        if v["type"] != "clearance" or len(v["items"]) != 2:
            continue
        m = re.search(r"clearance ([\d.]+) mm; actual ([\d.]+) mm", v["description"])
        if not m or float(m.group(1)) - float(m.group(2)) > 0.02:
            continue
        via = [i for i in v["items"] if i["description"].startswith("Via [") and
               i["description"].split("[")[1].split("]")[0] in HIDDEN]
        trk = [i for i in v["items"] if i["description"].startswith("Track [")]
        if via and trk:
            fixes.append(((via[0]["pos"]["x"], via[0]["pos"]["y"]), (trk[0]["pos"]["x"], trk[0]["pos"]["y"]),
                          float(m.group(1)) - float(m.group(2)) + 0.004))
    board = pcbnew.LoadBoard(PCB)
    tracks = [t for t in board.GetTracks() if t.GetClass() != "PCB_VIA"]
    vias = [t for t in board.GetTracks() if t.GetClass() == "PCB_VIA"]
    moved = 0
    for (vx, vy), (tx, ty), d in fixes:
        v = min(vias, key=lambda o: math.hypot(pcbnew.ToMM(o.GetPosition().x) - vx, pcbnew.ToMM(o.GetPosition().y) - vy))
        p = v.GetPosition()
        t = min(tracks, key=lambda o: math.hypot(pcbnew.ToMM(o.GetStart().x + o.GetEnd().x) / 2 - tx,
                                                  pcbnew.ToMM(o.GetStart().y + o.GetEnd().y) / 2 - ty))
        a, b = t.GetStart(), t.GetEnd()
        ax, ay, bx, by = (pcbnew.ToMM(c) for c in (a.x, a.y, b.x, b.y))
        px, py = pcbnew.ToMM(p.x), pcbnew.ToMM(p.y)
        L2 = (bx - ax) ** 2 + (by - ay) ** 2
        k = 0 if L2 == 0 else max(0, min(1, ((px - ax) * (bx - ax) + (py - ay) * (by - ay)) / L2))
        cx, cy = ax + k * (bx - ax), ay + k * (by - ay)
        n = math.hypot(px - cx, py - cy) or 1
        new = pcbnew.VECTOR2I(pcbnew.FromMM(px + (px - cx) / n * d), pcbnew.FromMM(py + (py - cy) / n * d))
        for o in tracks:
            if o.GetNetCode() == v.GetNetCode():
                if o.GetStart() == p:
                    o.SetStart(new)
                if o.GetEnd() == p:
                    o.SetEnd(new)
        v.SetPosition(new)
        moved += 1
    if moved:
        pcbnew.ZONE_FILLER(board).Fill(board.Zones())
        pcbnew.SaveBoard(PCB, board)
        gen_pcb.post_process(PCB)
    print(f"\n@moved {moved} plane vias out of a clearance")
    sys.stdout.flush()


def widen():
    """The router necks tracks down past obstacles (to 0.11 mm here): bring every such neck
    back to 0.15 mm, or 0.13, or 0.12, wherever that clears everything (KiCad's DRC decides,
    and names the segment it objects to by net, layer and length)."""
    import json
    import gen_pcb
    board = pcbnew.LoadBoard(PCB)
    key = lambda t: (t.GetStart().x, t.GetStart().y, t.GetEnd().x, t.GetEnd().y)  # noqa: E731
    orig = {key(t): t.GetWidth() for t in board.GetTracks()
            if t.GetClass() != "PCB_VIA" and not t.IsLocked() and t.GetWidth() < pcbnew.FromMM(0.15)}
    kept = {}
    for w in (0.15, 0.13, 0.12):
        trial = [t for t in board.GetTracks() if t.GetClass() != "PCB_VIA" and key(t) in orig and key(t) not in kept]
        for t in trial:
            t.SetWidth(pcbnew.FromMM(w))
        pcbnew.ZONE_FILLER(board).Fill(board.Zones())
        pcbnew.SaveBoard(PCB, board)
        out = os.path.join(tempfile.mkdtemp(), "drc.json")
        subprocess.run(["kicad-cli", "pcb", "drc", "--format", "json", "-o", out, PCB], capture_output=True, check=True)
        bad = [i["description"] for v in json.load(open(out))["violations"]
               if v["type"] in ("clearance", "shorting_items", "tracks_crossing", "solder_mask_bridge")
               for i in v["items"] if i["description"].startswith("Track [")]
        named = set()
        for d in bad:          # "Track [net] on B.Cu, length 0.4270 mm"
            m = re.match(r"Track \[(.*)\] on (\S+), length ([\d.]+) mm", d)
            if m:
                named.add((m.group(1), m.group(2), round(float(m.group(3)), 3)))
        for t in trial:
            if (t.GetNetname(), t.GetLayerName(), round(pcbnew.ToMM(t.GetLength()), 3)) in named:
                t.SetWidth(orig[key(t)])
            else:
                kept[key(t)] = w
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(PCB, board)
    gen_pcb.post_process(PCB)
    n15 = sum(1 for w in kept.values() if w == 0.15)
    n13 = sum(1 for w in kept.values() if w == 0.13)
    print(f"\n@necks: {len(orig)}; {n15} back to 0.15 mm, {n13} to 0.13, {len(kept) - n15 - n13} to 0.12, "
          f"{len(orig) - len(kept)} left")
    sys.stdout.flush()


def _step(*args):
    """Each KiCad step runs in a fresh process: its Python module does not survive loading a
    board twice, or a session import."""
    r = subprocess.run([sys.executable, os.path.abspath(__file__)] + list(args), capture_output=True, text=True)
    out = [l for l in r.stdout.splitlines() if l.startswith("@")]
    assert out, f"step {args} failed (rc={r.returncode}): out={r.stdout[-400:]!r} err={r.stderr[-800:]!r}"
    return out[-1][1:]


def route_once(a, extra):
    assert a.jar and os.path.exists(a.jar), "set FREEROUTING_JAR or --jar"
    tmp = tempfile.mkdtemp()
    dsn, ses = os.path.join(tmp, "nuts.dsn"), os.path.join(tmp, "nuts.ses")
    _step("--export", dsn)
    cmd = [a.java, "-jar", a.jar, "-de", dsn, "-do", ses, "-mp", str(a.passes), "--gui.enabled=false"] + extra
    if a.threads:
        cmd += ["-mt", str(a.threads)]
    r = subprocess.run(cmd, cwd=tmp, capture_output=True, text=True)
    log = os.path.join(HERE, "autoroute.log")
    with open(log, "w") as fh:
        fh.write(r.stdout + r.stderr)
    assert r.returncode == 0 and os.path.exists(ses), f"Freerouting failed, see {log}"
    _step("--import", ses)
    print(" ", _step("--finish"))
    print(" ", _step("--prune"))
    print(" ", _step("--repair"))
    print(" ", _step("--widen"))
    print(" ", _step("--repair"))


def export(dsn):
    board = pcbnew.LoadBoard(PCB)
    # outer ground pours go (re-poured after routing); the chassis ring stays
    outer = [z for z in board.Zones() if z.GetLayer() in (pcbnew.F_Cu, pcbnew.B_Cu) and z.GetNetname() == "GND"]
    for z in outer:
        board.Remove(z)
    for z in board.Zones():
        z.UnFill()
    # pads the layout wants more room round (ROUTE_PAD_GROW of the layout module, by reference
    # prefix): shown to the router this much larger, so its usual clearance from them becomes
    # that much more from the real pad while it can still connect to them (export only)
    import importlib
    import gen_pcb
    grow = getattr(importlib.import_module(gen_pcb.LAYOUT), "ROUTE_PAD_GROW", {})
    for f in board.GetFootprints():
        g = grow.get(f.GetReference().rstrip("0123456789"))
        if g:
            for p in f.Pads():
                p.SetSize(p.GetSize() + pcbnew.VECTOR2I(pcbnew.FromMM(2 * g), pcbnew.FromMM(2 * g)))
    # pin-1 marks (ROUTE_MARK_CLEAR of the layout module): no vias on them
    mark = getattr(importlib.import_module(gen_pcb.LAYOUT), "ROUTE_MARK_CLEAR", None)
    if mark is not None:
        import layout
        for _ref, x0, y0, x1, y1 in layout.silk_marks(board):
            z = pcbnew.ZONE(board)
            z.SetIsRuleArea(True)
            z.SetDoNotAllowTracks(False)
            z.SetDoNotAllowVias(True)
            z.SetDoNotAllowPads(False)
            z.SetDoNotAllowFootprints(False)
            (z.SetDoNotAllowZoneFills if hasattr(z, "SetDoNotAllowZoneFills") else z.SetDoNotAllowCopperPour)(False)
            z.SetLayerSet(pcbnew.LSET.AllCuMask())
            ol = z.Outline()
            ol.NewOutline()
            for px, py in ((x0 - mark, y0 - mark), (x1 + mark, y0 - mark), (x1 + mark, y1 + mark), (x0 - mark, y1 + mark)):
                ol.Append(pcbnew.FromMM(px), pcbnew.FromMM(py))
            board.Add(z)
    # Freerouting ignores KiCad's copper-to-edge rule: show it a keep-out band along the edge
    edge = pcbnew.FromMM(EDGE_BAND)
    drws = board.GetDrawings()
    for i in range(len(drws)):
        d = drws[i].Cast()
        if d.GetLayer() != pcbnew.Edge_Cuts or d.GetShape() != pcbnew.SHAPE_T_SEGMENT:
            continue
        a, b = d.GetStart(), d.GetEnd()
        x0, x1 = sorted((a.x, b.x))
        y0, y1 = sorted((a.y, b.y))
        z = pcbnew.ZONE(board)
        z.SetIsRuleArea(True)
        z.SetDoNotAllowTracks(True)
        z.SetDoNotAllowVias(True)
        z.SetDoNotAllowPads(False)
        z.SetDoNotAllowFootprints(False)
        (z.SetDoNotAllowZoneFills if hasattr(z, "SetDoNotAllowZoneFills") else z.SetDoNotAllowCopperPour)(False)
        z.SetLayerSet(pcbnew.LSET.AllCuMask())
        ol = z.Outline()
        ol.NewOutline()
        for px, py in ((x0 - edge, y0 - edge), (x1 + edge, y0 - edge), (x1 + edge, y1 + edge), (x0 - edge, y1 + edge)):
            ol.Append(px, py)
        board.Add(z)
    # layout keep-outs for the router only (ROUTE_KEEPOUTS of the layout module): the hand-
    # routed RGMII and serial pairs' corridors
    lay_mod = importlib.import_module(gen_pcb.LAYOUT)
    for layer, poly in getattr(lay_mod, "ROUTE_KEEPOUTS", []):
        z = pcbnew.ZONE(board)
        z.SetIsRuleArea(True)
        z.SetDoNotAllowTracks(True)
        z.SetDoNotAllowVias(True)
        z.SetDoNotAllowPads(False)
        z.SetDoNotAllowFootprints(False)
        (z.SetDoNotAllowZoneFills if hasattr(z, "SetDoNotAllowZoneFills") else z.SetDoNotAllowCopperPour)(False)
        z.SetLayer({"F.Cu": pcbnew.F_Cu, "B.Cu": pcbnew.B_Cu}[layer])
        ol = z.Outline()
        ol.NewOutline()
        for px, py in poly:
            ol.Append(gen_pcb.mm(px, py))
        board.Add(z)
    # Keep router out of header tabs (y > 27.05) and vias >= 0.80 mm clear of CAGE exterior
    for poly, block_tracks in [
        ([(0, 27.05), (gen_pcb.W, 27.05), (gen_pcb.W, gen_pcb.H + 1), (0, gen_pcb.H + 1)], True),
    ] + ([
        ([(lay_mod.CAGE[0] - 0.82, lay_mod.CAGE[1] - 0.82), (lay_mod.CAGE[0] - 0.02, lay_mod.CAGE[1] - 0.82),
          (lay_mod.CAGE[0] - 0.02, lay_mod.CAGE[3] + 0.82), (lay_mod.CAGE[0] - 0.82, lay_mod.CAGE[3] + 0.82)], False),
        ([(lay_mod.CAGE[0] - 0.82, lay_mod.CAGE[3] + 0.02), (lay_mod.CAGE[2], lay_mod.CAGE[3] + 0.02),
          (lay_mod.CAGE[2], lay_mod.CAGE[3] + 0.82), (lay_mod.CAGE[0] - 0.82, lay_mod.CAGE[3] + 0.82)], False),
    ] if hasattr(lay_mod, "CAGE") else []):
        z = pcbnew.ZONE(board)
        z.SetIsRuleArea(True)
        z.SetDoNotAllowTracks(block_tracks)
        z.SetDoNotAllowVias(True)
        z.SetDoNotAllowPads(False)
        z.SetDoNotAllowFootprints(False)
        (z.SetDoNotAllowZoneFills if hasattr(z, "SetDoNotAllowZoneFills") else z.SetDoNotAllowCopperPour)(False)
        z.SetLayerSet(pcbnew.LSET.AllCuMask())
        ol = z.Outline()
        ol.NewOutline()
        for px, py in poly:
            ol.Append(gen_pcb.mm(px, py))
        board.Add(z)
    assert pcbnew.ExportSpecctraDSN(board, dsn), "DSN export failed"
    # the cage-interior keep-out only bans components, but the DSN export makes it a full
    # obstacle; placement is done, so drop it for routing (the board keeps it)
    t = open(dsn).read()
    inner = '(keepout "" (polygon F.Cu 0  -8600 6125  5900 6125  5900 -6125  -8600 -6125  -8600 6125))'
    assert t.count(inner) == 1, "cage-interior keep-out not found in the DSN"
    t = t.replace(inner, "")
    # ground and +3V3 reach their planes through the fan-out and the pours: hide their pins,
    # or the router insists on joining them with tracks (and skips its optimiser)
    # a hair of margin on every clearance: the router's geometry lands a few um short of
    # KiCad's rule now and then
    t = re.sub(r"\(clearance ([\d.]+)", lambda m: "(clearance %g" % (float(m.group(1)) + 5), t)
    for net in HIDDEN:
        t, n = re.subn(r'(\(net "?' + re.escape(net) + r'"?\n\s*)\(pins [^)]*\)', r"\1(pins)", t)
        assert n == 1, net
    open(dsn, "w").write(t)
    print("\n@exported")
    sys.stdout.flush()


def import_session(ses):
    """Fresh process: KiCad crashes when a script loads the same board twice."""
    board = pcbnew.LoadBoard(PCB)
    # Record fixed copper of hidden nets as plain Python tuples (avoids KiCad 10 Duplicate() SWIG leaks)
    keep = []
    for t in board.GetTracks():
        if t.GetNetname() in HIDDEN:
            if t.GetClass() == "PCB_VIA":
                p = t.GetPosition()
                keep.append(("via", t.GetNetname(), (p.x, p.y), t.GetWidth(pcbnew.F_Cu), t.GetDrillValue(), t.IsLocked()))
            else:
                a, b = t.GetStart(), t.GetEnd()
                keep.append(("trk", t.GetNetname(), t.GetLayer(), (a.x, a.y), (b.x, b.y), t.GetWidth(), t.IsLocked()))
    assert pcbnew.ImportSpecctraSES(board, ses), "session import failed"
    netinfo = {n.GetNetname(): n for n in board.GetNetsByName().values() if n.GetNetname()}
    for t in list(board.GetTracks()):
        if t.GetNetname() in HIDDEN:
            board.Remove(t)
    for item in keep:
        if item[0] == "via":
            _, net, (x, y), w, dr, lk = item
            v = pcbnew.PCB_VIA(board)
            v.SetPosition(pcbnew.VECTOR2I(x, y))
            v.SetWidth(w)
            v.SetDrill(dr)
            v.SetNet(netinfo[net])
            v.SetLocked(lk)
            board.Add(v)
        else:
            _, net, lyr, (x0, y0), (x1, y1), w, lk = item
            tr = pcbnew.PCB_TRACK(board)
            tr.SetStart(pcbnew.VECTOR2I(x0, y0))
            tr.SetEnd(pcbnew.VECTOR2I(x1, y1))
            tr.SetLayer(lyr)
            tr.SetWidth(w)
            tr.SetNet(netinfo[net])
            tr.SetLocked(lk)
            board.Add(tr)

    pcbnew.SaveBoard(PCB, board)
    print("\n@imported")
    sys.stdout.flush()
    os._exit(0)


def finish():
    """Fresh process (KiCad's Python types break after a session import or a Remove()):
    read the copper once, decide in plain Python what the router left dangling (vias with
    copper on one layer only, unlocked track ends that touch nothing of their net), remove
    it, fill the zones, save."""
    import gen_pcb
    board = pcbnew.LoadBoard(PCB)
    items = []
    for t in board.GetTracks():
        if t.GetClass() == "PCB_VIA":
            p = t.GetPosition()
            items.append(dict(obj=t, via=True, net=t.GetNetCode(), name=t.GetNetname(), locked=t.IsLocked(),
                              pts=[(p.x, p.y)], layer=None, w=0))
        else:
            a, b = t.GetStart(), t.GetEnd()
            items.append(dict(obj=t, via=False, net=t.GetNetCode(), name=t.GetNetname(), locked=t.IsLocked(),
                              pts=[(a.x, a.y), (b.x, b.y)], layer=t.GetLayer(), w=t.GetWidth()))
    pads = [(pd.GetNetCode(), pd) for pd in board.GetPads()]
    necks = sum(1 for it in items if not it["via"] and it["w"] < pcbnew.FromMM(0.15))
    # zero-length segments (left where two points snapped to one pad centre, or by the router)
    # carry nothing; they go first, so they don't make a dangling end look connected
    zero = {k for k, it in enumerate(items) if not it["via"] and it["pts"][0] == it["pts"][1]}
    alive = [k for k in range(len(items)) if k not in zero]
    # Quantize endpoints to 5 um grid so 1-50 nm Specctra SES rounding never looks disconnected!
    def qkey(net, p):
        return (net, round(p[0] / 5000), round(p[1] / 5000))

    def near_keys(net, p):
        qx, qy = round(p[0] / 5000), round(p[1] / 5000)
        return [(net, qx + dx, qy + dy) for dx in (-1, 0, 1) for dy in (-1, 0, 1)]

    removed_v = removed_t = 0
    while True:
        ends, layers = {}, {}
        for k in alive:
            it = items[k]
            for p in it["pts"]:
                qk = qkey(it["net"], p)
                ends.setdefault(qk, []).append(k)
                if not it["via"]:
                    layers.setdefault(qk, set()).add(it["layer"])
        dead = []
        for k in alive:
            it = items[k]
            if it["locked"]:
                continue
            if it["via"]:
                if it["name"] not in HIDDEN:
                    lyrs = set()
                    for nk in near_keys(it["net"], it["pts"][0]):
                        lyrs |= layers.get(nk, set())
                    if len(lyrs) < 2:
                        dead.append(k)
                continue
            for p in it["pts"]:
                nbrs = set()
                for nk in near_keys(it["net"], p):
                    nbrs.update(ends.get(nk, ()))
                if len(nbrs) > 1:
                    continue
                if any(n == it["net"] and pd.HitTest(pcbnew.VECTOR2I(*p)) for n, pd in pads):
                    continue
                dead.append(k)
                break
        if not dead:
            break
        for k in dead:
            alive.remove(k)
            if items[k]["via"]:
                removed_v += 1
            else:
                removed_t += 1
    keep = set(alive)
    for k, it in enumerate(items):
        if k not in keep:
            board.Remove(it["obj"])
    # the router necks tracks down past obstacles, sometimes under the fab minimum (JLC 0.09,
    # our rule 0.1): widen those to 0.1; vias with a thin annular ring get a larger pad
    widened = 0
    for k in keep:
        it = items[k]
        if not it["via"] and it["w"] < pcbnew.FromMM(0.1):
            it["obj"].SetWidth(pcbnew.FromMM(0.1))
            widened += 1
        if it["via"]:
            v = it["obj"]
            if v.GetWidth(pcbnew.F_Cu) - v.GetDrillValue() < pcbnew.FromMM(0.2):
                v.SetWidth(v.GetDrillValue() + pcbnew.FromMM(0.2))
    board.BuildConnectivity()
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(PCB, board)
    gen_pcb.post_process(PCB)
    print(f"\n@removed {len(zero)} zero-length segments, {removed_v} dangling vias and {removed_t} dangling track segments; "
          f"{necks} track segments under 0.15 mm, {widened} widened to 0.1 mm")
    sys.stdout.flush()


if __name__ == "__main__":
    if "--export" in sys.argv:
        export(sys.argv[sys.argv.index("--export") + 1])
    elif "--widen" in sys.argv:
        widen()
    elif "--import" in sys.argv:
        import_session(sys.argv[sys.argv.index("--import") + 1])
    elif "--finish" in sys.argv:
        finish()
    elif "--prune" in sys.argv:
        prune()
    elif "--repair" in sys.argv:
        repair()
    else:
        main()
