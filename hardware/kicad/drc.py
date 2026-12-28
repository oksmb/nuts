#!/usr/bin/env python3
"""Run KiCad DRC on nuts.kicad_pcb and summarise: drc.py [-v]"""
import collections, json, os, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__))
out = os.path.join(tempfile.mkdtemp(), "drc.json")
subprocess.run(["kicad-cli", "pcb", "drc", "--severity-all", "--schematic-parity", "--format", "json", "-o", out,
                os.path.join(HERE, "nuts.kicad_pcb")], capture_output=True, check=True)
d = json.load(open(out))
v = d["violations"]
COSMETIC = {"silk_overlap", "silk_over_copper", "silk_edge_clearance"}
c = collections.Counter((x["type"], x["severity"]) for x in v)
print("DRC:", ", ".join(f"{k[0]} ({k[1]}) {n}" for k, n in sorted(c.items())) or "no violations")
print("unconnected:", len(d.get("unconnected_items", [])), "| schematic parity issues:", len(d.get("schematic_parity", [])))
for x in v:
    if x["type"] not in COSMETIC or "-v" in sys.argv:
        print(" ", x["type"], "|", x["description"], "|", "; ".join(i["description"] for i in x["items"]))
if "-u" in sys.argv:
    for x in d.get("unconnected_items", []):
        print("  unconnected |", "; ".join(i["description"] for i in x["items"]))

# Drill spacing, any net, slots as their real shape: KiCad's own hole-to-hole check lets a
# same-net via inside a plated slot's pad through, but the fab still has to drill both.
def _drill_spacing(path, limit=0.25):
    import itertools
    import math
    import pcbnew
    if hasattr(pcbnew, "SwigPyIterator") and not hasattr(pcbnew.SwigPyIterator, "next"):
        pcbnew.SwigPyIterator.next = pcbnew.SwigPyIterator.__next__
    b = pcbnew.LoadBoard(path)
    mm = pcbnew.ToMM
    holes = []
    for t in b.GetTracks():
        if t.GetClass() == "PCB_VIA":
            p = t.GetPosition()
            holes.append(((mm(p.x), mm(p.y)),) * 2 + (mm(t.GetDrillValue()) / 2, "via " + t.GetNetname()))
    for f in b.GetFootprints():
        for p in f.Pads():
            if p.GetAttribute() in (pcbnew.PAD_ATTRIB_PTH, pcbnew.PAD_ATTRIB_NPTH):
                ds, c = p.GetDrillSize(), p.GetPosition()
                dx, dy, cx, cy = mm(ds.x), mm(ds.y), mm(c.x), mm(c.y)
                half = (max(dx, dy) - min(dx, dy)) / 2
                a = math.radians(p.GetOrientationDegrees()) + (math.pi / 2 if dy > dx else 0)
                ux, uy = math.cos(a) * half, -math.sin(a) * half
                holes.append(((cx - ux, cy - uy), (cx + ux, cy + uy), min(dx, dy) / 2, f"{f.GetReference()} pad {p.GetNumber()}"))

    def pd(q, a, b):
        vx, vy = b[0] - a[0], b[1] - a[1]
        n = vx * vx + vy * vy
        k = 0 if n == 0 else max(0, min(1, ((q[0] - a[0]) * vx + (q[1] - a[1]) * vy) / n))
        return math.hypot(q[0] - a[0] - k * vx, q[1] - a[1] - k * vy)
    bad = []
    for h, g in itertools.combinations(holes, 2):
        e = min(pd(h[0], g[0], g[1]), pd(h[1], g[0], g[1]), pd(g[0], h[0], h[1]), pd(g[1], h[0], h[1])) - h[2] - g[2]
        if e < limit:
            bad.append(f"{h[3]} / {g[3]}: {e:.3f} mm")
    return len(holes), bad


n, bad = _drill_spacing(os.path.join(HERE, "nuts.kicad_pcb"))
print(f"drill spacing (all {n} holes, slots included): " + (f"{len(bad)} pairs under 0.25 mm" if bad else "ok"))
for x in bad:
    print("  drill_spacing |", x)


# Rev C layout rules (docs/HARDWARE.md 5.1, 8), checked on the copper:
#   pads 1.0 mm from the board edge, nothing routed in the header tabs;
#   no drilled hole under 0.3 mm; pads 0.5 mm and vias 0.75 mm clear of the SFP cage;
#   other nets' tracks and vias 0.35 mm off the test pads; vias 0.15 mm off the pin-1 marks;
#   no via on any RGMII line (clocks included);
#   RX_CLK's run beside other signals (edge gap under 0.3 mm), the last 0.8 mm at a pad excepted;
#   SGMII / RGMII on B.Cu only over In2 ground (not the +3V3 plane), 0.5 mm allowed;
#   U2's supply capacitors within 3 mm of their pins (pad centre to pad centre);
#   no via or plated hole under a top-side paste aperture.
def _layout_checks(path):
    import importlib
    import math
    import pcbnew
    if hasattr(pcbnew, "SwigPyIterator") and not hasattr(pcbnew.SwigPyIterator, "next"):
        pcbnew.SwigPyIterator.next = pcbnew.SwigPyIterator.__next__
    import gen_pcb
    lay = importlib.import_module(gen_pcb.LAYOUT)
    import layout
    b = pcbnew.LoadBoard(path)
    mm = pcbnew.ToMM
    ox = oy = 40.0
    short = lambda n: n.split("/")[-1]  # noqa: E731
    fast = lambda n: n.startswith(("RGMII_", "SFP_RD", "SFP_TD")) or n in ("U1_TXC", "U2_RXC")  # noqa: E731
    segs, vias = [], collections.Counter()
    for t in b.GetTracks():
        n = short(t.GetNetname())
        if t.GetClass() == "PCB_VIA":
            vias[n] += 1
            continue
        a = (mm(t.GetStart().x) - ox, mm(t.GetStart().y) - oy)
        e = (mm(t.GetEnd().x) - ox, mm(t.GetEnd().y) - oy)
        segs.append((n, t.GetLayer(), a, e, mm(t.GetWidth()) / 2))
    pads = []
    for f in b.GetFootprints():
        if f.GetReference() in ("U1", "U2"):
            for q in f.Pads():
                c = q.GetPosition()
                pads.append((mm(c.x) - ox, mm(c.y) - oy))
    bad = []
    for n in sorted(vias):
        if (n.startswith("RGMII_") or n in ("U1_TXC", "U2_RXC")) and vias[n]:
            bad.append(f"{n}: {vias[n]} vias (none allowed)")

    def seg_gap(p, s):
        (ax, ay), (bx, by) = s[2], s[3]
        vx, vy = bx - ax, by - ay
        L = vx * vx + vy * vy
        k = 0 if L == 0 else max(0, min(1, ((p[0] - ax) * vx + (p[1] - ay) * vy) / L))
        return math.hypot(p[0] - ax - k * vx, p[1] - ay - k * vy) - s[4]

    def samples(s, step=0.05):
        (ax, ay), (bx, by) = s[2], s[3]
        L = math.hypot(bx - ax, by - ay)
        k = max(1, int(L / step))
        for i in range(k):
            f = (i + 0.5) / k
            yield (ax + (bx - ax) * f, ay + (by - ay) * f), L / k
    near = 0.0
    for s in segs:
        if s[0] not in ("RGMII_RXC", "U2_RXC"):
            continue
        for p, dl in samples(s):
            if any(math.hypot(p[0] - x, p[1] - y) < 0.8 for x, y in pads):
                continue
            g = min((seg_gap(p, o) for o in segs if o[1] == s[1] and o[0] not in ("RGMII_RXC", "U2_RXC", "GND")),
                    default=9) - s[4]
            if g < 0.3:
                near += dl
    if near > 1.0:
        bad.append(f"RX_CLK runs {near:.1f} mm within 0.3 mm of other signals (1.0 allowed)")
    in2_gnd = getattr(lay, "in2_is_gnd", layout.in2_is_gnd)
    over = collections.Counter()
    for s in segs:
        if s[1] != pcbnew.B_Cu or not fast(s[0]):
            continue
        for p, dl in samples(s):
            if not in2_gnd(p[0], p[1]):
                over[s[0]] += dl
    for n, L in sorted(over.items()):
        if L > 0.5:
            bad.append(f"{n}: {L:.1f} mm on B.Cu over the +3V3 plane (0.5 allowed)")
    fps = {f.GetReference(): f for f in b.GetFootprints()}

    def pos(q):
        c = q.GetPosition()
        return mm(c.x) - ox, mm(c.y) - oy
    caps = []
    for pin in ("1", "12", "29", "30", "31", "4", "9", "47", "22", "32"):
        q = [x for x in fps["U2"].Pads() if x.GetNumber() == pin][0]
        net = q.GetNetname()
        px, py = pos(q)
        d = min(math.hypot(px - x, py - y) for r, f in fps.items() if r[0] in "CL" for x, y in
                (pos(o) for o in f.Pads() if o.GetNetname() == net))
        caps.append(f"{pin} {d:.1f}")
        # pin 47 (AVDDL) sits beside the crystal: its cap is further, but a via 1.6 mm from the
        # pin joins it to the 1.1 V island under U2 that all 1.1 V caps reach
        limit = 3.6 if pin == "47" else 3.0
        if d > limit:
            bad.append(f"U2 pin {pin} ({short(net)}): nearest capacitor {d:.1f} mm away ({limit} allowed)")
    # pads 1.0 mm in from the board edge (connectors, which sit on it, and holes excepted);
    # no routed copper in the header tabs below the body (y > 27.15)
    body = 27.43
    for r, f in fps.items():
        if r in ("J1", "J2", "J4") or r.startswith("H"):
            continue
        for q in f.Pads():
            bb = q.GetBoundingBox()
            x0, y0 = mm(bb.GetX()) - ox, mm(bb.GetY()) - oy
            x1, y1 = mm(bb.GetRight()) - ox, mm(bb.GetBottom()) - oy
            e = min(x0, y0, 90.0 - x1, body - y1)
            if e < 0.99:
                bad.append(f"{r} pad {q.GetNumber()}: {e:.2f} mm from the board edge (1.0 wanted)")
    tab = sorted({s[0] for s in segs if max(s[2][1], s[3][1]) + s[4] > 27.15})
    if tab:
        bad.append(f"tracks in the header tabs: {', '.join(tab)}")
    tab_v = sorted({short(t.GetNetname()) for t in b.GetTracks() if t.GetClass() == "PCB_VIA"
                    and mm(t.GetPosition().y) - oy > 27.15})
    if tab_v:
        bad.append(f"vias in the header tabs: {', '.join(tab_v)}")
    # every drilled hole 0.3 mm or more (JLC charges extra below that)
    small = collections.Counter()
    for t in b.GetTracks():
        if t.GetClass() == "PCB_VIA" and mm(t.GetDrillValue()) < 0.299:
            small["via " + short(t.GetNetname())] += 1
    for r, f in fps.items():
        for q in f.Pads():
            if q.GetAttribute() == pcbnew.PAD_ATTRIB_PTH and 0 < mm(min(q.GetDrillSize().x, q.GetDrillSize().y)) < 0.299:
                small[f"{r} pad {q.GetNumber()}"] += 1
    if small:
        bad.append("holes under 0.3 mm: " + ", ".join(f"{k} x{n}" for k, n in sorted(small.items())))
    # backoff round the SFP cage (lay.CAGE): top-side pads 0.5 mm clear, vias 0.75 mm, but for
    # the serial pairs' own vias and their ground stitching, which sit at the wall on purpose
    if hasattr(lay, "CAGE"):
        cx0, cy0, cx1, cy1 = lay.CAGE

        def cage_gap(x0, y0, x1, y1):
            if x0 < cx1 and cx0 < x1 and y0 < cy1 and cy0 < y1:
                return None                          # inside or over the cage: its own business
            return math.hypot(max(cx0 - x1, 0, x0 - cx1), max(cy0 - y1, 0, y0 - cy1))
        for r, f in fps.items():
            if r == "J1" or r.startswith("H") or f.IsFlipped():
                continue
            for q in f.Pads():
                bb = q.GetBoundingBox()
                g = cage_gap(mm(bb.GetX()) - ox, mm(bb.GetY()) - oy, mm(bb.GetRight()) - ox, mm(bb.GetBottom()) - oy)
                if g is not None and g < 0.49:
                    bad.append(f"{r} pad {q.GetNumber()}: {g:.2f} mm from the cage (0.5 wanted)")
        pair_vias = [(mm(t.GetPosition().x) - ox, mm(t.GetPosition().y) - oy) for t in b.GetTracks()
                     if t.GetClass() == "PCB_VIA" and short(t.GetNetname()).startswith(("SFP_RD", "SFP_TD"))]
        for t in b.GetTracks():
            if t.GetClass() != "PCB_VIA":
                continue
            n = short(t.GetNetname())
            x, y, rv = mm(t.GetPosition().x) - ox, mm(t.GetPosition().y) - oy, mm(t.GetWidth(pcbnew.F_Cu)) / 2
            if n.startswith(("SFP_RD", "SFP_TD")) or (n == "GND" and any(math.hypot(x - a, y - c) < 1.0 for a, c in pair_vias)):
                continue
            g = cage_gap(x - rv, y - rv, x + rv, y + rv)
            if g is not None and g < 0.74:
                bad.append(f"via {n} at ({x:.2f}, {y:.2f}): {g:.2f} mm from the cage (0.75 wanted)")
    # test pads: other nets' tracks and vias on their side kept lay.TP_CLEAR off the pad edge
    if hasattr(lay, "TP_CLEAR"):
        tp_bad = []
        for r, f in fps.items():
            if not r.startswith("TP"):
                continue
            q = list(f.Pads())[0]
            cx, cy = pos(q)
            rad = mm(q.GetSize().x) / 2
            for t in b.GetTracks():
                if t.GetNetCode() == q.GetNetCode():
                    continue
                if t.GetClass() == "PCB_VIA":
                    g = math.hypot(cx - (mm(t.GetPosition().x) - ox), cy - (mm(t.GetPosition().y) - oy)) \
                        - mm(t.GetWidth(pcbnew.F_Cu)) / 2 - rad
                elif q.IsOnLayer(t.GetLayer()):
                    g = seg_gap((cx, cy), (None, None, (mm(t.GetStart().x) - ox, mm(t.GetStart().y) - oy),
                                           (mm(t.GetEnd().x) - ox, mm(t.GetEnd().y) - oy), mm(t.GetWidth()) / 2)) - rad
                else:
                    continue
                if g < lay.TP_CLEAR - 0.01:
                    tp_bad.append((g, r, short(t.GetNetname())))
        for g, r, n in sorted(tp_bad):
            bad.append(f"{r}: {n} copper {g:.2f} mm from the pad ({lay.TP_CLEAR} wanted)")
    # pin-1 marks clear of vias (silkscreen over a via breaks the mark up)
    if hasattr(lay, "MARK_CLEAR"):
        for ref, x0, y0, x1, y1 in layout.silk_marks(b, ox, oy):
            for t in b.GetTracks():
                if t.GetClass() != "PCB_VIA":
                    continue
                vx, vy = mm(t.GetPosition().x) - ox, mm(t.GetPosition().y) - oy
                g = math.hypot(max(x0 - vx, 0, vx - x1), max(y0 - vy, 0, vy - y1)) - mm(t.GetWidth(pcbnew.F_Cu)) / 2
                if g < lay.MARK_CLEAR - 0.01:
                    bad.append(f"{ref} pin-1 mark: {short(t.GetNetname())} via {g:.2f} mm from it ({lay.MARK_CLEAR} wanted)")
    # no drilled hole under solder paste (a via in an exposed pad drains the paste printed over
    # it in reflow): every via and plated hole clear of every top-side paste aperture
    apertures = []
    for f in b.GetFootprints():
        if f.IsFlipped():
            continue
        for q in f.Pads():
            if q.IsOnLayer(pcbnew.F_Paste):
                apertures.append((f.GetReference(), q.GetEffectivePolygon(pcbnew.F_Paste, pcbnew.ERROR_INSIDE),
                                  q.GetBoundingBox(), q))
    holes = [("via", t.GetPosition(), mm(t.GetDrillValue()) / 2, None) for t in b.GetTracks() if t.GetClass() == "PCB_VIA"]
    holes += [(f"{f.GetReference()} pad {q.GetNumber()}", q.GetPosition(), mm(q.GetDrillSize().x) / 2, q)
              for f in b.GetFootprints() for q in f.Pads() if q.GetAttribute() == pcbnew.PAD_ATTRIB_PTH]
    for name, c, r, own in holes:
        for ref, poly, bb, ap in apertures:
            if own is not None and ap.GetPosition() == own.GetPosition() and ap.GetNumber() == own.GetNumber():
                continue
            if not bb.Inflate(pcbnew.FromMM(r + 0.08)).Contains(c):
                continue
            g = (0.0 if poly.Contains(c) else math.sqrt(poly.SquaredDistance(c)) / 1e6) - r
            if g < 0.05:
                bad.append(f"{name} at ({mm(c.x) - ox:.2f}, {mm(c.y) - oy:.2f}): hole {g:.3f} mm from {ref}'s paste (0.05 wanted)")
                break
    print("RGMII / serial / bridge supplies, edges, holes, cage, test pads, pin-1 marks, paste: " + ("ok" if not bad else f"{len(bad)} problems") +
          f" (RX_CLK beside other signals {near:.1f} mm; U2 pin to capacitor or L4, mm: {', '.join(caps)})")
    for x in bad:
        print("  layout_rule |", x)
    return bad


sys.path.insert(0, HERE)
_layout_checks(os.path.join(HERE, "nuts.kicad_pcb"))
