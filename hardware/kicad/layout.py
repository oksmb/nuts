"""Placement and routing for gen_pcb.py: the 90 x 30 mm board, cage lying down.

Coordinates are mm from the board's top-left corner, y down; the Flipper edge
is the bottom (y = H). Parts on the top side, except the SWD and test pads
(bottom side, bare copper). The header is through-hole.

Floor plan (docs/HARDWARE.md 5.2, layout C):
  left edge   USB-C J4 (opening outwards), ESD U6 straight behind it
  left        co-processor U1, USB pins towards J4, RGMII corner towards U2;
              LEDs and button in the top-left corner; power OR-ing and the
              3.3 V buck in the bottom-left corner, next to header pin 1
  middle      bridge PHY U2, serial pins facing the cage
  right       SFP cage J1 along the top, mouth on the right edge; between U2 and
              the cage only the serial-pair vias and U2's clock/management exits
  under cage  a 7 mm strip: module supply switch and filters (below the cage's
              back end), module pull-ups, UART resistors, cage-to-ground parts
"""
import math

import pcbnew

from gen_pcb import FOOT, H, NOTCH, PIN1_X, PIN_ROW, STEP, W  # noqa: F401

# anchors
JX, JY = W - 35.40, 9.0          # J1 origin (connector centre); cage front (datum X) on the right edge
U1X, U1Y = 19.0, 10.0
U2X, U2Y = 39.0, 9.6


def hdr(n):
    """x of Flipper header pin n."""
    return PIN1_X + 2.54 * (n - 1) + (17.78 - 2.54 if n >= 9 else 0)


# The bridge PHY keeps the orientation of the first layout (rotated 180, serial pins to
# the right), so its local support parts and rails (proven there) move over by this offset.
_DX, _DY = U2X - 42.0, U2Y - 35.3


def t(x, y):
    return (round(x + _DX, 3), round(y + _DY, 3))


def tp(pts):
    return [t(x, y) for x, y in pts]


def _t3(x, y, r):
    return t(x, y) + (r,)


# ---------------------------------------------------------------------------
# Fixed parts: (x, y, rotation in degrees, KiCad convention: counter-clockwise)
# ---------------------------------------------------------------------------
PLACE = {
    "J2": (PIN1_X, PIN_ROW, 0),
    "J1": (JX, JY, 180),
    "U1": (U1X, U1Y, 90),           # USB pins left, RGMII at the bottom-right corner
    "U2": (U2X, U2Y, 180),          # serial pins right, RGMII along the bottom
    "J4": (3.65, 10.6, 270),        # USB-C, receptacle front on the left edge
    "U6": (11.65, 9.85, 180),       # ESD, flow-through: D- up to it, D+ level with U1's D+, BOOT0 passes below
    # top-left corner: button, LEDs
    "SW1": (3.6, 1.95, 0),
    "D1": (8.6, 1.0, 180), "R19": (11.4, 1.0, 180),
    "D2": (8.6, 2.75, 180), "R20": (11.4, 2.75, 180),
    "R28": (13.4, 2.75, 90),
    "R26": (10.7, 5.9, 0), "R27": (10.7, 6.9, 0),         # VBUS sense, above the ESD part
    # USB-C CC pull-downs and sense resistors, below the ESD part
    "R24": (10.0, 13.5, 90), "R25": (11.0, 13.5, 90), "R29": (12.0, 13.5, 90), "R30": (13.0, 13.5, 90),
    "C15": (13.35, 15.6, 0),
    # bottom-left: VBUS, OR-ing, buck (input cap at VIN, inductor at SW, output cap at the inductor)
    "C44": (2.6, 17.0, 0), "U5": (6.0, 17.3, 0), "C1": (8.2, 17.3, 90),
    "C4": (9.3, 20.6, 90), "R1": (10.4, 20.6, 90), "R2": (11.5, 20.6, 90),
    "C3": (1.2, 23.4, 90), "L3": (4.3, 23.7, 180), "U3": (8.5, 23.5, 0), "C2": (11.6, 23.6, 90),
    # below U1: crystal, VDDA filter, decoupling
    "Y1": (16.2, 19.4, 0), "C22": (13.4, 20.2, 90), "C23": (17.0, 17.0, 0),
    "C12": (25.0, 13.8, 0), "R21": (25.0, 15.2, 0),        # VIO cap and TXC resistor clear of the RX exits
    # VDDA filter below the RX bundle (VDDA leaves U1 through a via inside its pin ring)
    "FB1": (23.4, 22.4, 0), "C18": (25.7, 22.4, 90), "C19": (26.9, 22.4, 90),
    # by the header: reset and boot straps
    "R11": (39.8, 22.6, 90), "C21": (41.0, 22.6, 90), "R12": (42.2, 22.6, 90),
    # top band: U1 bulk, MDIO pull-up, U2 bulk, PHY reset pull-down
    "C17": (24.6, 3.6, 0), "R4": (26.6, 0.75, 0),
    "C40": (32.4, 1.1, 0), "C27": (29.0, 2.6, 0), "C28": (30.95, 2.6, 0), "R14": (27.6, 4.6, 0),
    # bridge PHY support: the first layout's arrangement, moved with U2
    "Y2": _t3(32.6, 34.3, 0), "C24": _t3(34.9, 37.55, 270), "C25": _t3(33.7, 31.5, 90),
    "R3": _t3(35.9, 32.55, 180), "C39": _t3(36.3, 37.05, 270),
    "C41": _t3(31.0, 39.8, 90), "C42": _t3(31.0, 42.0, 90),
    "C35": _t3(33.4, 39.8, 90), "C36": _t3(32.2, 39.8, 90), "C37": _t3(33.4, 42.0, 90), "C38": _t3(32.2, 42.0, 90),
    # strip under the cage, back end: module filters at the VccR/VccT exits, the switch below
    "L2": (48.6, 19.6, 0), "L1": (54.4, 19.6, 180), "C8": (51.5, 20.0, 90),
    "C9": (47.0, 21.7, 0), "C11": (49.7, 21.7, 0), "C10": (53.2, 21.7, 0),
    "U4": (51.5, 24.3, 0), "C7": (56.0, 23.3, 0), "C5": (48.0, 23.4, 0), "R15": (48.0, 24.6, 0),
    "C6": (54.6, 25.6, 0),
    # module pull-ups where the slow lines leave the cage; UART resistors by header pins 14/13
    "R5": (59.6, 18.35, 90), "R6": (60.8, 18.35, 90), "R7": (62.0, 18.35, 90),
    "R8": (63.2, 18.35, 90), "R9": (64.4, 18.35, 90), "R10": (65.6, 18.35, 90),
    "R17": (hdr(14), 22.4, 90), "R18": (hdr(13), 22.4, 90),
    # cage to ground, on a tab of the chassis pour
    "C43": (83.8, 18.3, 270), "R16": (85.0, 18.3, 270),
}

# Parts placed relative to a pin of an IC: (ic, pin, distance beyond the pad,
# shift along the side, rotation relative to the side: 0 = radial)
NEAR = {
    # U1 decoupling, one per supply group (HARDWARE.md 4.2)
    "C20": ("U1", "1", 1.45, 0.6, 0),       # VBAT
    "C13": ("U1", "32", 1.45, 0.0, 0),      # VIO/VDD 31/32
    "C14": ("U1", "50", 1.45, 0.0, 0),      # VSS/VDD/VIO 49-51
    "R13": ("U1", "28", 1.45, 0.0, 0),      # BOOT1
    # U2, top side: +3V3 pins 20, 25 and 1V8 pins 19, 26 (shifted apart: the pins are 0.5 mm apart)
    "C29": ("U2", "20", 1.35, -0.4, 0),
    "C33": ("U2", "19", 1.35, 0.7, 0),
    "C30": ("U2", "25", 1.35, 0.5, 0),
    "C34": ("U2", "26", 1.35, -0.9, 0),
    "C32": ("U2", "15", 1.35, -0.2, 0),      # 1V8, for pin 3 (pin 3 is between the serial pairs)
    "C31": ("U2", "36", 1.35, 0.0, 0),       # REG_IN, left side
    # U2, bottom: RXC source resistor; right: VDDO, CLK125 source resistor
    "R22": ("U2", "46", 1.35, 0.0, 0),
    "C26": ("U2", "11", 1.35, 0.0, 0),
    "R23": ("U2", "9", 1.35, 0.0, 0),
}

# bottom side: SWD pads and test pads (bare copper, probe access)
BOTTOM = {
    "J3": (4.4, 10.6 - 5.08, 270),          # under the USB-C receptacle, clear of its shell pins
    "TP1": (8.0, 20.0, 0), "TP2": (27.0, 22.0, 0), "TP3": (52.0, 26.4, 0), "TP4": (66.0, 21.0, 0),
    "TP5": t(34.4, 40.28) + (0,), "TP6": t(34.4, 42.48) + (0,),   # on the 1V8 / 1V0 vias
    "TP7": (U2X + 6.85, U2Y - 0.75, 0),     # on its own via at R23's output: no stub on the clock
    "TP8": (41.0, 1.3, 0), "TP9": (43.0, 1.3, 0), "TP10": (45.0, 1.3, 0),
    "TP11": (76.0, 21.0, 0), "TP12": (68.0, 9.0, 0), "TP13": (70.5, 9.0, 0),
}

# mounting holes for a printed bracket (board-only footprints), one in each bottom corner
HOLES = [(17.6, 25.0), (86.6, 23.5)]

# ---------------------------------------------------------------------------
# Mirrored layout: cage on the left (mouth on the left edge), USB-C on the right.
# The tables above are the previous cage-right arrangement. The U2/cage cluster and the
# U1/USB-C cluster come over rotated 180 degrees (that turns U1 to 270: USB to the right,
# RGMII towards U2, and the module-control, UART and MDIO pins down towards the strip and
# the header); the module supply, pull-ups and chassis parts are mirrored; the rest is
# placed anew. Routing is redone for this arrangement in the next step.
# ---------------------------------------------------------------------------
PLACEMENT_ONLY = False
OLD_PLACE, OLD_BOTTOM, OLD_NEAR = PLACE, BOTTOM, NEAR


def _rc(p):            # U2 / cage cluster: 180 degrees about (45, 9) (the cage keeps its rows)
    x, y, r = p
    return (round(90 - x, 3), round(18 - y, 3), (r + 180) % 360)


def _ru(p):            # U1 / USB-C cluster: 180 degrees about (45, 10.5)
    x, y, r = p
    return (round(90 - x, 3), round(21 - y, 3), (r + 180) % 360)


def _mx(p):            # mirrored left-right (two-pin parts keep their pin order along the axis)
    x, y, r = p
    return (round(90 - x, 3), y, (r + 180) % 360 if r % 180 == 0 else r)


PLACE = {"J2": (PIN1_X, PIN_ROW, 0)}
for _ref in ("J1", "U2", "Y2", "C24", "C25", "R3", "C39", "C41", "C42", "C35", "C36", "C37", "C38",
             "C40", "C27", "C28", "R14"):
    PLACE[_ref] = _rc(OLD_PLACE[_ref])
for _ref in ("U1", "J4", "U6", "R26", "R27", "R24", "R25", "R29", "R30", "C15", "C12", "R21", "C17", "R4"):
    PLACE[_ref] = _ru(OLD_PLACE[_ref])
for _ref in ("L2", "L1", "C8", "C9", "C11", "C10", "U4", "C7", "C5", "C6",
             "R5", "R6", "R7", "R8", "R9", "R10", "C43", "R16"):
    PLACE[_ref] = _mx(OLD_PLACE[_ref])
PLACE.update({
    # above U1 (its oscillator pins are on that side now): crystal and load caps, VBAT cap
    "Y1": (73.2, 3.6, 0), "C22": (72.8, 1.1, 0), "C23": (74.8, 1.1, 0), "C20": (65.0, 4.4, 180),
    # VDDA filter below U1 (VDDA leaves through a via inside the pin ring)
    "FB1": (69.0, 17.6, 0), "C18": (71.4, 17.6, 90), "C19": (72.6, 17.6, 90),
    # top-right corner: button and LEDs
    "SW1": (86.4, 2.0, 0), "D1": (80.4, 1.0, 180), "D2": (80.4, 2.75, 180),
    "R19": (77.6, 1.0, 180), "R20": (77.6, 2.75, 180), "R28": (82.6, 4.3, 0),
    # bottom-right: power OR-ing next to USB-C, buck, feedback divider
    "C44": (75.5, 20.3, 0), "U5": (78.0, 18.0, 0), "C1": (80.4, 18.0, 90),
    "C4": (80.7, 20.6, 90), "R1": (79.6, 20.6, 90), "R2": (78.5, 20.6, 90),
    "C3": (88.8, 23.4, 90), "L3": (85.7, 23.7, 0), "U3": (81.5, 23.5, 180), "C2": (78.4, 23.6, 90),
    # module supply: U4's pull-down clear of the header
    "R15": (41.0, 26.6, 0),
    # by the header: reset and boot straps (pins 7, 6); UART resistors (pins 14, 13)
    "R11": (19.6, 22.6, 90), "C21": (20.8, 22.6, 90), "R12": (22.0, 22.6, 90),
    "R17": (hdr(14), 22.4, 90), "R18": (hdr(13), 22.4, 90),
})
# Placement review before routing: keep the RGMII band, the lower U1-U2 gap and the
# ground under U1's bottom pins (the slow bundle) free of parts.
PLACE.update({
    # PHY 1.8 V / 1.0 V decoupling below the PHY's bottom-right corner; the 1.8 V row shares
    # C34's row (pad 1 up) so one F.Cu bar joins them to pin 26
    "C35": (55.35, 14.12, 270), "C36": (56.55, 14.12, 270), "C41": (57.75, 14.12, 270),
    "C37": (55.35, 16.32, 270), "C38": (56.55, 16.32, 270), "C42": (57.75, 16.32, 270),
    # PHY 3.3 V bulk and decoupling above the serial pairs, by the VDDO pins 49/52;
    # PHY reset pull-down on the reset line below pin 16; MDIO pull-up beside it
    "C40": (45.0, 1.0, 0), "C27": (44.0, 2.6, 0), "C28": (45.9, 2.6, 0),
    "R14": (48.5, 16.0, 180), "R4": (46.3, 15.6, 270),
    # top-right corner: LED and button lines come straight up from U1 pins 64-66
    "R19": (78.35, 1.0, 0), "R20": (78.35, 2.75, 0), "D1": (80.9, 1.0, 180), "D2": (80.9, 2.75, 180),
    "R28": (85.2, 4.42, 180),
    # U1 pin 1 / 68 corner: VDD and VBAT decoupling, ground pads facing (shared via)
    "C15": (76.15, 7.6, 90), "C20": (76.15, 5.55, 270),
    # NRST pull-up and filter near U1 (NRST leaves U1 through a via inside the pin ring)
    "R11": (79.5, 4.55, 0), "C21": (79.5, 5.6, 180),
    # USB-C CC: each pair beside its own pin, CC2 above the data lines, CC1 below;
    # VBUS divider beside them, under the ESD part
    "R25": (79.25, 7.9, 90), "R30": (80.3, 7.9, 90),
    "R27": (76.75, 13.9, 270), "R26": (77.8, 13.9, 90), "R24": (78.85, 13.9, 270), "R29": (79.9, 13.9, 270),
    # VDDA filter and U1 bulk out of the slow bundle's way (below U1's power corner / in the
    # free area right of the header)
    "FB1": (75.55, 17.3, 270), "C18": (73.3, 18.35, 180), "C19": (73.3, 19.4, 180),
    "C17": (71.0, 22.5, 0),
    # power OR-ing turned so each input faces its source: VBUS (pin 3) towards USB-C with
    # its cap C44 on that side, the Flipper's 5 V (pin 6) towards the header with C1
    "U5": (78.0, 18.0, 180), "C44": (80.5, 18.0, 270), "C1": (76.45, 20.35, 270),
    # buck input cap between U3's VIN and ground pins, below it
    "C2": (82.6, 26.3, 0),
    # module pull-ups turned round: signal pad away from the cage wall, where a via fits
    # (R8 pulls MOD_ABS to +3V3, not the module rail: its plane via needs the lower side)
    **{r: (x, 18.35, 270) for r, x in (("R5", 30.4), ("R6", 29.2), ("R7", 28.0), ("R9", 25.6), ("R10", 24.4))},
})
NEAR = {k: v for k, v in OLD_NEAR.items() if k != "C20"}
NEAR["C13"] = ("U1", "32", 1.45, 0.2, 0)     # nudged up: PHY_NRST (pin 33) leaves below it
BOTTOM = {"J3": _ru(OLD_BOTTOM["J3"])}
for _ref in ("TP7", "TP8", "TP9", "TP10", "TP12", "TP13"):
    BOTTOM[_ref] = _rc(OLD_BOTTOM[_ref])
BOTTOM.update({"TP5": (58.85, 13.64, 0), "TP6": (58.85, 15.84, 0)})   # on the 1V8 / 1V0 bar vias
BOTTOM.update({"TP1": (75.0, 26.0, 0), "TP2": (60.0, 22.0, 0), "TP3": (38.0, 26.4, 0),
               "TP4": (24.0, 21.0, 0), "TP11": (14.0, 21.0, 0)})
HOLES = [(3.4, 23.5), (86.5, 19.0)]

# silkscreen reference positions where the footprint default collides with something
REF_AT = {}


def _mm(v):
    return pcbnew.ToMM(v)


REF_SIZE = 0.8          # silkscreen reference height (the board rule's minimum; 0.15 mm stroke)


def _place_refs(board, fps, mm):
    """Silkscreen references that stay on silk (ICs, connectors, crystals, LEDs, inductors):
    try spots around the part's courtyard, nearest first, and take the first whose text
    clears every pad, every other silkscreen item and the board edge; if none, the
    reference goes to the fabrication layer (assembly drawing) like the passives'."""
    ox, oy = _mm(mm(0, 0).x), _mm(mm(0, 0).y)

    def rect(bb, grow=0.0):
        return (_mm(bb.GetX()) - ox - grow, _mm(bb.GetY()) - oy - grow,
                _mm(bb.GetRight()) - ox + grow, _mm(bb.GetBottom()) - oy + grow)

    def hit(a, b):
        return a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]

    obstacles = {pcbnew.F_SilkS: [], pcbnew.B_SilkS: []}
    pads = {pcbnew.F_SilkS: [], pcbnew.B_SilkS: []}
    for fp in board.GetFootprints():
        for p in fp.Pads():
            for silk, cu in ((pcbnew.F_SilkS, pcbnew.F_Cu), (pcbnew.B_SilkS, pcbnew.B_Cu)):
                if p.IsOnLayer(cu):
                    pads[silk].append(rect(p.GetBoundingBox(), 0.15))
        for g in fp.GraphicalItems():
            if g.GetLayer() in obstacles:
                obstacles[g.GetLayer()].append((fp.GetReference(), rect(g.GetBoundingBox(), 0.15)))
    edge = (0.5, 0.5, W - 0.5, None)
    order = sorted(fps.values(), key=lambda f: -_mm(f.GetCourtyard(pcbnew.F_CrtYd).BBox().GetWidth() or 1))
    for fp in order:
        ref = fp.Reference()
        if ref.GetLayer() not in (pcbnew.F_SilkS, pcbnew.B_SilkS) or not ref.IsVisible():
            continue
        silk = ref.GetLayer()
        ref.SetTextSize(pcbnew.VECTOR2I(pcbnew.FromMM(REF_SIZE), pcbnew.FromMM(REF_SIZE)))
        ref.SetTextThickness(pcbnew.FromMM(0.15))
        cy = fp.GetCourtyard(pcbnew.B_CrtYd if fp.IsFlipped() else pcbnew.F_CrtYd)
        x0, y0, x1, y1 = rect(cy.BBox()) if cy.OutlineCount() else rect(fp.GetBoundingBox())
        cx, cyy = (x0 + x1) / 2, (y0 + y1) / 2
        g = 0.55
        cands = []
        for d in (0, 1.0, -1.0, 2.0, -2.0):
            cands += [(cx + d, y0 - g, 0), (cx + d, y1 + g, 0), (x0 - g, cyy + d, 90), (x1 + g, cyy + d, 90)]
        cands += [(cx, cyy, 0)]
        placed = False
        for x, y, ang in cands:
            ref.SetTextAngleDegrees(ang)
            ref.SetPosition(mm(x, y))
            r = rect(ref.GetBoundingBox(), 0.05)
            low = H if (FOOT[0] < x < NOTCH[0] or NOTCH[1] < x < FOOT[1]) else H - STEP
            if r[0] < edge[0] or r[1] < 0.5 or r[2] > edge[2] or r[3] > low - 0.5:
                continue
            if any(hit(r, p) for p in pads[silk]):
                continue
            if any(o != fp.GetReference() and hit(r, b) for o, b in obstacles[silk]):
                continue
            obstacles[silk].append((None, r))
            placed = True
            break
        if not placed:
            ref.SetLayer(pcbnew.B_Fab if fp.IsFlipped() else pcbnew.F_Fab)
            ref.SetTextAngleDegrees(0)
            ref.SetPosition(fp.GetPosition())


def place(board, fps, mm):
    ox, oy = _mm(mm(0, 0).x), _mm(mm(0, 0).y)
    for ref, (x, y, rot) in PLACE.items():
        fp = fps[ref]
        fp.SetPosition(mm(x, y))
        fp.SetOrientationDegrees(rot)
    for ref in ("J2", "J4"):           # through-hole grounds: solid to the pours
        for p in fps[ref].Pads():
            if p.GetNetname() == "GND" and p.GetAttribute() == pcbnew.PAD_ATTRIB_PTH:
                p.SetLocalZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
    for ref, (x, y, rot) in BOTTOM.items():
        fp = fps[ref]
        fp.SetPosition(mm(x, y))
        fp.SetOrientationDegrees(rot)
        fp.SetLayerAndFlip(pcbnew.B_Cu)
    # small passives are too dense for readable silkscreen: their references go to the
    # fabrication layer (assembly drawing); ICs, connectors, crystals, LEDs, inductors keep theirs
    for ref, fp in fps.items():
        if ref[0] in "RC" or ref.startswith(("FB", "TP")):
            fp.Reference().SetLayer(pcbnew.B_Fab if fp.IsFlipped() else pcbnew.F_Fab)
    for ref, (x, y) in REF_AT.items():
        fps[ref].Reference().SetPosition(mm(x, y))
        fps[ref].Reference().SetTextAngleDegrees(0)
    for ref, (ic, pin, dist, shift, rrot) in NEAR.items():
        icfp = fps[ic]
        pad = [p for p in icfp.Pads() if p.GetNumber() == pin][0]
        c = icfp.GetPosition()
        p = pad.GetPosition()
        dx, dy = _mm(p.x - c.x), _mm(p.y - c.y)
        # outward axis: the larger component of pad - centre
        if abs(dx) > abs(dy):
            n = (math.copysign(1, dx), 0)
        else:
            n = (0, math.copysign(1, dy))
        half = min(_mm(pad.GetBoundingBox().GetWidth()), _mm(pad.GetBoundingBox().GetHeight())) / 2
        half = max(_mm(pad.GetBoundingBox().GetWidth()), _mm(pad.GetBoundingBox().GetHeight())) / 2
        px, py = _mm(p.x) - ox, _mm(p.y) - oy
        cx = px + n[0] * (half + dist) + (-n[1]) * shift
        cy = py + n[1] * (half + dist) + n[0] * shift
        # 0402 pad 1 towards the IC: footprint axis is x, pad 1 at -x
        ang = {(1, 0): 0, (-1, 0): 180, (0, 1): 270, (0, -1): 90}[(int(n[0]), int(n[1]))]
        fp = fps[ref]
        fp.SetPosition(mm(cx, cy))
        fp.SetOrientationDegrees((ang + rrot) % 360)
    _place_refs(board, fps, mm)
    for i, (x, y) in enumerate(HOLES):
        fp = pcbnew.FootprintLoad("/usr/share/kicad/footprints/MountingHole.pretty", "MountingHole_2.2mm_M2")
        fp.SetReference(f"H{i + 1}")
        fp.Reference().SetVisible(False)
        fp.SetPosition(mm(x, y))
        fp.SetAttributes(fp.GetAttributes() | pcbnew.FP_BOARD_ONLY | pcbnew.FP_EXCLUDE_FROM_BOM |
                         pcbnew.FP_EXCLUDE_FROM_POS_FILES)
        board.Add(fp)


# ---------------------------------------------------------------------------
# Routing helpers
# ---------------------------------------------------------------------------
F, B, IN1, IN2 = pcbnew.F_Cu, pcbnew.B_Cu, pcbnew.In1_Cu, pcbnew.In2_Cu
SGMII_W = 0.15

PAD_INDEX = []    # (net name, x0, y0, x1, y1, cx, cy, layer set) in board mm, filled by route()


def _pad_index(board, mm):
    ox, oy = pcbnew.ToMM(mm(0, 0).x), pcbnew.ToMM(mm(0, 0).y)
    PAD_INDEX.clear()
    for fp in board.GetFootprints():
        for p in fp.Pads():
            bb, c = p.GetBoundingBox(), p.GetPosition()
            PAD_INDEX.append((p.GetNetname(), pcbnew.ToMM(bb.GetX()) - ox, pcbnew.ToMM(bb.GetY()) - oy,
                              pcbnew.ToMM(bb.GetRight()) - ox, pcbnew.ToMM(bb.GetBottom()) - oy,
                              pcbnew.ToMM(c.x) - ox, pcbnew.ToMM(c.y) - oy, p.GetLayerSet()))


def _snap(netname, layer, pts):
    """Start/end a track at the centre of a same-net pad it touches (autorouters only count
    a connection that reaches the pad's origin)."""
    pts = list(pts)
    for idx in (0, -1):
        x, y = pts[idx]
        for n, x0, y0, x1, y1, cx, cy, ls in PAD_INDEX:
            if n == netname and ls.Contains(layer) and x0 - 0.01 <= x <= x1 + 0.01 and y0 - 0.01 <= y <= y1 + 0.01:
                if (cx, cy) != (x, y):
                    if idx == 0:
                        pts.insert(0, (cx, cy))
                    else:
                        pts.append((cx, cy))
                break
    return pts


def _track(board, mm, net, layer, pts, w):
    pts = _snap(net.GetNetname(), layer, pts)
    for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
        if (x0, y0) == (x1, y1):
            continue
        t_ = pcbnew.PCB_TRACK(board)
        t_.SetStart(mm(x0, y0))
        t_.SetEnd(mm(x1, y1))
        t_.SetWidth(pcbnew.FromMM(w))
        t_.SetLayer(layer)
        t_.SetNet(net)
        t_.SetLocked(True)          # fixed: the autorouter must not move it
        board.Add(t_)


def _via(board, mm, net, x, y, d=0.5, drill=0.2):
    v = pcbnew.PCB_VIA(board)
    v.SetPosition(mm(x, y))
    v.SetWidth(pcbnew.FromMM(d))
    v.SetDrill(pcbnew.FromMM(drill))
    v.SetNet(net)
    v.SetLocked(True)
    board.Add(v)


# --- serial pairs: U2 (right side) -> J1 rear row (x 47.5-49.5), 100 ohm --------------
# At U2 the order is TD_N, TD_P, (1V8), RD_N, RD_P from the top; at the cage it is RD_N,
# RD_P, ..., TD_P, TD_N. RD drops to B.Cu at the pads and climbs to the top on B.Cu; TD
# crosses over it on F.Cu, swaps P/N with one layer change (TD_P drops first, TD_N passes
# over it), and both cross the cage's back wall on B.Cu between its solder tails
# (y 4.2 / 9.0 / 13.8). In2 is ground under all of it. Vias in the cage sit in the 0.8 mm
# band between the wall and the pads, each with a ground via beside it.
JV = JX - 5.55                              # via column inside the cage (47.05)
SERIAL = {
    # net: (F.Cu from the pad, B.Cu path, F.Cu stub into the J1 pad)
    "SFP_RD_N": ([(42.938, 12.35), (43.85, 12.35)],
                 [(43.85, 12.35), (43.85, 6.4), (JV, 6.4)], [(JV, 6.4), (JX - 4.1, 6.4)]),
    "SFP_RD_P": ([(42.938, 12.85), (44.45, 12.85)],
                 [(44.45, 12.85), (44.45, 7.2), (JV, 7.2)], [(JV, 7.2), (JX - 4.1, 7.2)]),
    "SFP_TD_P": ([(42.938, 11.35), (45.6, 11.35)],
                 [(45.6, 11.35), (45.75, 11.2), (JV, 11.2)], [(JV, 11.2), (JX - 4.1, 11.2)]),
    "SFP_TD_N": ([(42.938, 10.85), (46.0, 10.85), (46.25, 11.1), (46.25, 12.0)],
                 [(46.25, 12.0), (JV, 12.0)], [(JV, 12.0), (JX - 4.1, 12.0)]),
}
# ground vias: rear-row ground pins (11, 14, 17, 20) in the via column, and one beside each
# U2-side pair via (return current follows the signal through the layer change)
J1_GND = {"11": (JV, 5.6), "14": (JV + 0.1, 8.0), "17": (JV, 10.4), "20": (JV + 0.1, 12.8)}
PAIR_GND_VIAS = [(43.85, 13.45), (44.45, 13.95), (45.6, 12.5), (46.25, 12.85)]

# --- module supply: VccR (pin 15) / VccT (pin 16) leave the cage downwards on B.Cu,
# through its bottom wall left of the tail at x 51.0, to the filters in the header gap
SUPPLY = {
    # net: (F.Cu pad -> via, B.Cu path, via, F.Cu via -> inductor pad)
    "/SFP port/SFP_VCCR": ([(JX - 4.1, 8.8), (52.1, 8.8)],
                           [(52.1, 8.8), (50.95, 9.95), (50.95, 17.85)], (50.95, 17.85),
                           [(50.95, 17.85), (49.67, 19.6)]),
    "/SFP port/SFP_VCCT": ([(JX - 4.1, 9.6), (52.9, 9.6)],
                           [(52.9, 9.6), (51.75, 10.75), (51.75, 16.9), (52.4, 17.55), (52.4, 17.85)], (52.4, 17.85),
                           [(52.4, 17.85), (53.33, 19.6)]),
}
# U1 (rotated 90): VIO 17 at the bottom-right corner -> C12; VIO 51 joined to VDD 50 (-> C14)
U1_SUPPLY_F = [[(U1X + 3.2, U1Y + 3.94), (U1X + 3.2, U1Y + 4.45), (U1X + 4.0, U1Y + 4.45), (U1X + 5.52, U1Y + 3.8)],
               [(U1X - 3.2, U1Y - 3.94), (U1X - 3.2, U1Y - 4.55), (U1X - 2.8, U1Y - 4.55)]]
# U1 escapes for the slow lines on its 0.4 mm-pitch top and right sides (UART, module
# control, I2C): alternate pins drop inward to vias in the band between the pin ring and
# the exposed pad, the others to vias just outside the row; B.Cu carries them on.
def _u1_top_x(k):
    return U1X + 3.2 - 0.4 * (k - 35)


U1_ESC = {k: ((_u1_top_x(k), U1Y - 3.9375), (_u1_top_x(k), U1Y - (3.06 if k % 2 else 5.05)))
          for k in range(37, 46)}
U1_ESC[29] = ((U1X + 3.9375, U1Y - 1.2), (U1X + 3.06, U1Y - 1.2))      # SCL: inward
U1_ESC[30] = ((U1X + 3.9375, U1Y - 1.6), (U1X + 4.75, U1Y - 1.6))      # SDA: outward
# RGMII TX crosses the RX bundle between the chips, so it changes layer at both ends: at
# U1's right side alternate pins go inward / outward to vias, at U2's bottom row the pins
# drop to staggered vias just outside the pads; B.Cu in between.
for k, inward in ((26, True), (25, False), (24, True), (23, False), (19, True)):   # TXD3 TXD2 TXD1 TXD0 TXCTL
    y = U1Y - (-3.2 + 0.4 * (k - 18))
    U1_ESC[k] = ((U1X + 3.9375, y), (U1X + (3.06 if inward else 4.8), y))
# (rows below the pads chosen so VDDO pins 49 and 52 keep room for their plane vias)
U2_TX_ESC = {k: ((U2X - 3.25 + 0.5 * (k - 43), U2Y + 3.938), (U2X - 3.25 + 0.5 * (k - 43), U2Y + d))
             for k, d in ((50, 5.8), (51, 6.6), (54, 5.8), (55, 5.0), (56, 5.8))}   # TXD0 TXD1 TXD2 TXD3 TXCTL
# U2 pin 11 (VDDO) sits beside the ground island: its cap and plane via go above it
VDDO_F = [(42.938, 7.85), (44.22, 7.85), (43.75, 7.4), (43.75, 5.2)]
# CLK125 test pad: on a via right at R23's output, so the clock gets no stub
TP7_F = [(U2X + 6.18, U2Y - 0.75), (U2X + 6.85, U2Y - 0.75)]


# --- bridge PHY local rails: the first layout's routing, moved with U2 (see t()) ------
V18, V10 = "/PHY bridge/PHY_1V8", "/PHY bridge/PHY_1V0"
PHY_F = [  # (net, points, width) on F.Cu, first-layout coordinates
    (V18, [(45.5, 37.55), (45.05, 37.55)], 0.25),                      # pin 3 -> via
    (V18, [(43.25, 31.8), (43.25, 32.48)], 0.25),                      # pin 19 -> via
    (V18, [(39.75, 31.8), (39.75, 32.48)], 0.25),                      # pin 26 -> via
    (V18, [(38.5, 35.05), (39.15, 35.05)], 0.25),                      # pin 35 -> via
    (V18, [(38.5, 36.55), (38.85, 36.8), (39.15, 36.8)], 0.25),        # pin 38 -> via
    (V18, [(38.5, 37.05), (38.85, 36.8)], 0.25),                       # pin 39
    (V18, [(43.25, 30.92), (43.25, 30.6), (43.95, 30.06)], 0.25),      # pin 19 -> C33
    (V18, [(39.75, 30.92), (39.75, 30.6), (39.2, 30.06), (38.85, 30.06)], 0.25),  # pin 26 -> C34
    (V18, [(31.0, 40.28), (33.4, 40.28), (34.4, 40.28)], 0.4),         # C41-C36-C35 -> via
    (V10, [(45.5, 36.05), (44.5, 36.05)], 0.25),                       # pin 6 (between serial pins)
    (V10, [(44.5, 36.05), (44.5, 38.15), (39.4, 38.15)], 0.3),         # along the band
    (V10, [(39.4, 38.15), (39.0, 37.55), (38.5, 37.55)], 0.25),        # -> pin 40
    (V10, [(39.4, 38.15), (38.75, 38.4), (38.5, 38.55)], 0.2),         # -> pin 42 (clear of pin 43)
    (V10, [(39.4, 38.15), (39.75, 38.15)], 0.3),                       # -> via
    (V10, [(31.0, 42.48), (33.4, 42.48), (34.4, 42.48)], 0.4),         # C42-C38-C37 -> via
    ("/PHY bridge/PHY_REGCAP1", [(37.62, 36.05), (36.95, 36.4), (36.3, 36.57)], 0.25),  # pin 37 -> C39
    ("/PHY bridge/PHY_REGCAP2", [(37.62, 38.05), (36.8, 38.05), (36.3, 37.53)], 0.25),  # pin 41 -> C39
    ("/PHY bridge/PHY_RSET", [(37.62, 32.55), (36.41, 32.55)], 0.25),  # pin 30 -> R3
    ("/PHY bridge/PHY_XO", [(37.62, 34.05), (33.7, 34.05), (33.7, 33.45)], 0.2),     # pin 33 -> Y2.3
    ("/PHY bridge/PHY_XO", [(33.7, 33.45), (33.7, 31.98)], 0.2),       # -> C25
    ("/PHY bridge/PHY_XI", [(37.62, 34.55), (35.2, 34.55), (35.2, 36.3), (31.5, 36.3), (31.5, 35.15)], 0.2),  # pin 34 -> Y2.1
    ("/PHY bridge/PHY_XI", [(34.9, 36.3), (34.9, 37.07)], 0.2),        # -> C24
    ("+3V3", [(37.62, 35.55), (36.755, 35.55)], 0.25),                 # U2.36 (REG_IN) -> C31
    ("+3V3", [(40.25, 31.36), (40.25, 30.6), (40.75, 30.06)], 0.25),   # U2.25 -> C30
    ("+3V3", [(42.75, 31.36), (42.75, 30.6), (42.35, 30.06)], 0.25),   # U2.20 -> C29
    ("+3V3", [(40.75, 30.06), (42.35, 30.06)], 0.3),                   # C30 - C29
    ("GND", [(45.25, 31.36), (45.25, 32.1), (44.0, 33.4)], 0.2),       # U2.15 CONFIG -> exposed pad
]
PHY_VIAS = [(V18, 45.05, 37.55), (V18, 43.25, 32.48), (V18, 39.75, 32.48), (V18, 39.15, 35.05),
            (V18, 39.15, 36.8), (V18, 34.4, 40.28), (V10, 39.75, 38.15), (V10, 34.4, 42.48)]
PHY_B = [
    (V18, [(45.05, 37.55), (45.05, 32.48), (39.75, 32.48), (39.15, 33.08), (39.15, 36.8)], 0.3),
    (V18, [(39.15, 36.8), (37.0, 36.8), (34.4, 39.4), (34.4, 40.28)], 0.3),
    (V10, [(39.75, 38.15), (39.75, 41.6), (34.4, 41.6), (34.4, 42.48)], 0.3),
]


def _net(netinfo, name):
    if name in netinfo:
        return netinfo[name]
    hits = [n for k, n in netinfo.items() if k.endswith("/" + name)]
    assert len(hits) == 1, name
    return hits[0]


def route(board, fps, netinfo, mm):
    _pad_index(board, mm)
    for name, pts, w in PHY_F:
        _track(board, mm, _net(netinfo, name), F, tp(pts), w)
    for name, pts, w in PHY_B:
        _track(board, mm, _net(netinfo, name), B, tp(pts), w)
    for name, x, y in PHY_VIAS:
        _via(board, mm, _net(netinfo, name), *t(x, y))
    for name, (fan, bpath, stub) in SERIAL.items():
        net = _net(netinfo, name)
        _track(board, mm, net, F, fan, SGMII_W)
        _via(board, mm, net, *fan[-1], 0.45, 0.2)
        _track(board, mm, net, B, bpath, SGMII_W)
        _via(board, mm, net, *bpath[-1], 0.45, 0.2)
        _track(board, mm, net, F, stub, SGMII_W)
    gnd = netinfo["GND"]
    for pin, (x, y) in J1_GND.items():
        _via(board, mm, gnd, x, y, 0.45, 0.2)
        _track(board, mm, gnd, F, [(x, y), (JX - 4.1, y)], 0.3)
    for x, y in PAIR_GND_VIAS:
        _via(board, mm, gnd, x, y, 0.45, 0.2)
    for name, (stub, bpath, vend, fstub) in SUPPLY.items():
        net = _net(netinfo, name)
        _track(board, mm, net, F, stub, 0.4)
        _via(board, mm, net, *stub[-1], 0.6, 0.3)
        _track(board, mm, net, B, bpath, 0.4)
        _via(board, mm, net, *vend, 0.6, 0.3)
        _track(board, mm, net, F, fstub, 0.5)
    _track(board, mm, _net(netinfo, "PHY_CLK125"), F, TP7_F, 0.18)
    _via(board, mm, _net(netinfo, "PHY_CLK125"), *TP7_F[-1], 0.45, 0.2)
    _track(board, mm, netinfo["+3V3"], F, VDDO_F, 0.25)
    _via(board, mm, netinfo["+3V3"], *VDDO_F[-1])
    # IC supply pins to the decoupling cap placed against them (their pins are too close
    # together for a via each); neighbouring supply pins joined at the pad ends
    for ref, (ic, pin, *_r) in NEAR.items():
        if ic != "U1" and ref not in ("R22", "R23"):
            continue
        ipad = [p for p in fps[ic].Pads() if p.GetNumber() == pin][0]
        cpad = [p for p in fps[ref].Pads() if p.GetNetname() == ipad.GetNetname()][0]
        ox, oy = pcbnew.ToMM(mm(0, 0).x), pcbnew.ToMM(mm(0, 0).y)
        a = (pcbnew.ToMM(ipad.GetPosition().x) - ox, pcbnew.ToMM(ipad.GetPosition().y) - oy)
        b = (pcbnew.ToMM(cpad.GetPosition().x) - ox, pcbnew.ToMM(cpad.GetPosition().y) - oy)
        _track(board, mm, ipad.GetNet(), F, [a, b], 0.2)
    for pts in U1_SUPPLY_F:
        _track(board, mm, netinfo["+3V3"], F, pts, 0.2)
    vdda = _net(netinfo, "VDDA")
    _track(board, mm, vdda, F, [(U1X + 1.6, U1Y + 3.9375), (U1X + 1.6, U1Y + 3.4), (U1X + 1.75, U1Y + 3.06)], 0.25)
    _via(board, mm, vdda, U1X + 1.75, U1Y + 3.06, 0.45, 0.2)
    # VSS pin 18 (bottom-right corner, beside the exposed pad's corner): its own ground via
    _track(board, mm, netinfo["GND"], F, [(U1X + 3.9375, U1Y + 3.2), (U1X + 4.75, U1Y + 3.2)], 0.2)
    _via(board, mm, netinfo["GND"], U1X + 4.75, U1Y + 3.2, 0.45, 0.2)
    # CC2 sense (U1 pin 21, right side) to R30 on the far side of U1: inward via, B.Cu under
    # the package below the exposed-pad vias, up beside R30
    cc2 = _net(netinfo, "CC2_ADC")
    _track(board, mm, cc2, F, [(U1X + 3.9375, U1Y + 2.0), (U1X + 3.06, U1Y + 2.0)], 0.15)
    _via(board, mm, cc2, U1X + 3.06, U1Y + 2.0, 0.45, 0.2)
    _track(board, mm, cc2, B, [(U1X + 3.06, U1Y + 2.0), (U1X + 2.75, U1Y + 2.3), (U1X - 4.6, U1Y + 2.3),
                               (U1X - 6.0, U1Y + 2.25)], 0.15)
    _via(board, mm, cc2, U1X - 6.0, U1Y + 2.25, 0.45, 0.2)
    _track(board, mm, cc2, F, [(U1X - 6.0, U1Y + 2.25), (U1X - 6.0, U1Y + 2.99)], 0.15)
    # VSSA (pin 12) strapped straight to the exposed pad
    _track(board, mm, netinfo["GND"], F, [(U1X + 1.2, U1Y + 3.9375), (U1X + 1.2, U1Y + 2.6)], 0.15)
    for ic, esc in (("U1", U1_ESC), ("U2", U2_TX_ESC)):
        for k, (a, b) in esc.items():
            net = [p for p in fps[ic].Pads() if p.GetNumber() == str(k)][0].GetNet()
            _track(board, mm, net, F, [a, b], 0.15)
            _via(board, mm, net, *b, 0.45, 0.2)
    # U1 exposed pad: 3 x 3 thermal and ground vias (the footprint has none)
    for dx in (-1.6, 0, 1.6):
        for dy in (-1.6, 0, 1.6):
            _via(board, mm, netinfo["GND"], U1X + dx, U1Y + dy)


# ---------------------------------------------------------------------------
# Planes
# ---------------------------------------------------------------------------
def _zone(board, mm, net, layer, pts, priority=0, clearance=0.2, min_w=0.2, holes=(), solid=False):
    z = pcbnew.ZONE(board)
    z.SetLayer(layer)
    z.SetNet(net)
    ol = z.Outline()
    ol.NewOutline()
    for x, y in pts:
        ol.Append(mm(x, y))
    for hole in holes:
        ch = pcbnew.SHAPE_LINE_CHAIN()
        for x, y in hole:
            ch.Append(mm(x, y))
        ch.SetClosed(True)
        ol.AddHole(ch)
    z.SetAssignedPriority(priority)
    z.SetLocalClearance(pcbnew.FromMM(clearance))
    z.SetMinThickness(pcbnew.FromMM(min_w))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL if solid else pcbnew.ZONE_CONNECTION_THT_THERMAL)
    z.SetThermalReliefGap(pcbnew.FromMM(0.25))
    z.SetThermalReliefSpokeWidth(pcbnew.FromMM(0.3))
    board.Add(z)
    return z


WHOLE = [(-1, -1), (W + 1, -1), (W + 1, H + 1), (-1, H + 1)]


def outer_zones(board, netinfo, mm):
    """Ground pours on F.Cu and B.Cu (removed while autorouting, see autoroute.py)."""
    _zone(board, mm, netinfo["GND"], F, WHOLE)
    _zone(board, mm, netinfo["GND"], B, WHOLE)


def zones(board, netinfo, mm):
    gnd, p3 = netinfo["GND"], netinfo["+3V3"]
    outer_zones(board, netinfo, mm)
    _zone(board, mm, gnd, IN1, WHOLE)
    # In2: +3V3, except under the serial pairs and the module supply where they cross the
    # cage wall on B.Cu: ground there (B.Cu is 0.0994 mm from In2). A hole, not an overlap.
    x0, y0, x1, y1 = IN2_GND_ISLAND
    island = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
    _zone(board, mm, p3, IN2, WHOLE, holes=[island])
    _zone(board, mm, gnd, IN2, island)
    # cage ring on F.Cu: chassis copper joining all cage tails (TE: pour allowed, no tracks)
    _zone(board, mm, netinfo[CHASSIS], F, CHASSIS_POUR, priority=2, clearance=0.3,
          holes=[CAGE_INNER], solid=True)


# cage outline and its inner (track-allowed) area, board coordinates (J1 rotated 180)
CAGE_OUTLINE = (JX - 6.90, JY - 8.125, W, JY + 8.125)
CAGE_INNER = [(JX - 5.90, JY - 6.125), (JX + 8.60, JY - 6.125), (JX + 8.60, JY + 6.125), (JX - 5.90, JY + 6.125)]
# chassis pour: the cage ring plus a tab below its front corner for R16/C43
CHASSIS = "/SFP port/CHASSIS"
CHASSIS_POUR = [(JX - 6.90, JY - 8.125), (W, JY - 8.125), (W, JY + 8.125), (85.5, JY + 8.125), (85.5, 18.1),
                (83.3, 18.1), (83.3, JY + 8.125), (JX - 6.90, JY + 8.125)]
IN2_GND_ISLAND = (43.3, 5.7, 49.7, 14.4)     # In2 is ground here, not +3V3
IN2_GND_POLYS = None   # Rev 2: In2 ground islands as polygons (layout2.py); None: the rectangle


def _in_poly(x, y, poly):
    c = False
    for i in range(len(poly)):
        (x1, y1), (x2, y2) = poly[i], poly[(i + 1) % len(poly)]
        if (y1 > y) != (y2 > y) and x < x1 + (y - y1) * (x2 - x1) / (y2 - y1):
            c = not c
    return c


def in2_is_gnd(x, y, margin=0.0):
    """Is In2 ground (not +3V3) at (x, y), or within margin of it?"""
    if IN2_GND_POLYS is None:
        r = IN2_GND_ISLAND
        return r[0] - margin < x < r[2] + margin and r[1] - margin < y < r[3] + margin
    pts = [(x, y)] + [(x + dx * margin, y + dy * margin) for dx, dy in
                      ((1, 0), (-1, 0), (0, 1), (0, -1), (0.7, 0.7), (-0.7, 0.7), (0.7, -0.7), (-0.7, -0.7))]
    return any(_in_poly(px, py, poly) for poly in IN2_GND_POLYS for px, py in pts)

# ---------------------------------------------------------------------------
# Plane fan-out: every SMD pad on GND or +3V3 gets a short stub and a via into
# its plane before autorouting (autorouters handle plane connections poorly).
# ---------------------------------------------------------------------------
PLANE_NETS = {"GND": None, "+3V3": None}
FANOUT_VIA = (0.45, 0.2)
CLEAR = 0.2
FANOUT_EDGE = None     # copper-to-edge minimum for fan-out (None: Rev A/B's 0.6 mm centre rule)
FANOUT_SKIP = set()    # (ref, pad) already joined to their plane by a hand route
FANOUT_CAGE = 0.1      # fan-out vias' copper this far outside the cage outline at least
FANOUT_PAD_CLEAR = {}  # by reference prefix: fan-out vias this far from those parts' pads (else CLEAR)
FANOUT_MARK_CLEAR = None   # fan-out vias' copper this far from pin-1 marks (None: not checked)
FANOUT_HOLE_CLEAR = None   # fan-out vias' holes this far outside every SMD pad, any net (None: not
                           # checked); a hole in a pad drains its solder in reflow


def silk_marks(board, ox=0.0, oy=0.0):
    """Pin-1 marks: the small filled polygons on a footprint's silkscreen, as (ref, x0, y0, x1, y1)
    rectangles in mm (less ox, oy)."""
    out = []
    for f in board.GetFootprints():
        gi = f.GraphicalItems()
        for i in range(len(gi)):
            g = gi[i].Cast()
            if g.GetLayer() not in (pcbnew.F_SilkS, pcbnew.B_SilkS) or not isinstance(g, pcbnew.PCB_SHAPE):
                continue
            if g.GetShape() != pcbnew.SHAPE_T_POLY:
                continue
            bb = g.GetBoundingBox()
            r = (_mm(bb.GetX()) - ox, _mm(bb.GetY()) - oy, _mm(bb.GetRight()) - ox, _mm(bb.GetBottom()) - oy)
            if r[2] - r[0] < 1.5 and r[3] - r[1] < 1.5:
                out.append((f.GetReference(),) + r)
    return out


def _rect_dist(px, py, r):
    """Distance from a point to an axis-aligned rectangle (x0, y0, x1, y1)."""
    dx = max(r[0] - px, 0, px - r[2])
    dy = max(r[1] - py, 0, py - r[3])
    return math.hypot(dx, dy)


def _seg_dist(px, py, a, b):
    (ax, ay), (bx, by) = a, b
    vx, vy = bx - ax, by - ay
    L = vx * vx + vy * vy
    t_ = 0 if L == 0 else max(0, min(1, ((px - ax) * vx + (py - ay) * vy) / L))
    return math.hypot(px - ax - t_ * vx, py - ay - t_ * vy)


def fanout(board, fps, netinfo, mm):
    ox, oy = _mm(mm(0, 0).x), _mm(mm(0, 0).y)
    pads = []          # (net, rect)
    for fp in board.GetFootprints():
        for p in fp.Pads():
            bb = p.GetBoundingBox()
            pads.append((p.GetNetname(), (_mm(bb.GetX()) - ox, _mm(bb.GetY()) - oy,
                                          _mm(bb.GetRight()) - ox, _mm(bb.GetBottom()) - oy), p, fp))
    segs = []          # (net, a, b, half width)
    vias = []          # (net, x, y, r)
    for t in board.GetTracks():
        a = (_mm(t.GetStart().x) - ox, _mm(t.GetStart().y) - oy)
        if t.GetClass() == "PCB_VIA":
            vias.append((t.GetNetname(), a[0], a[1], _mm(t.GetWidth(pcbnew.F_Cu)) / 2))
        else:
            b = (_mm(t.GetEnd().x) - ox, _mm(t.GetEnd().y) - oy)
            segs.append((t.GetNetname(), a, b, _mm(t.GetWidth()) / 2))
    vr = FANOUT_VIA[0] / 2
    marks = [m[1:] for m in silk_marks(board, ox, oy)] if FANOUT_MARK_CLEAR is not None else []
    # drilled holes and slots of every pad (any net): a fan-out via keeps 0.25 mm from them
    # edge to edge (a same-net plated slot's pad would otherwise accept a via at its rim)
    drills = []
    for fp in board.GetFootprints():
        for p in fp.Pads():
            if p.GetAttribute() in (pcbnew.PAD_ATTRIB_PTH, pcbnew.PAD_ATTRIB_NPTH):
                ds, c = p.GetDrillSize(), p.GetPosition()
                dx, dy = _mm(ds.x), _mm(ds.y)
                half = (max(dx, dy) - min(dx, dy)) / 2
                ang = math.radians(p.GetOrientationDegrees()) + (math.pi / 2 if dy > dx else 0)
                ux, uy = math.cos(ang) * half, -math.sin(ang) * half
                cx, cy = _mm(c.x) - ox, _mm(c.y) - oy
                drills.append(((cx - ux, cy - uy), (cx + ux, cy + uy), min(dx, dy) / 2))

    def free_point(net, x, y, r):
        low = H if (FOOT[0] < x < NOTCH[0] or NOTCH[1] < x < FOOT[1]) else H - STEP
        if FANOUT_EDGE is None:
            if not (0.6 < x < W - 0.6 and 0.6 < y < low - 0.6):
                return False
        else:          # off the edges by FANOUT_EDGE, and out of the header tabs altogether
            e = FANOUT_EDGE + r
            if not (e < x < W - e and e < y < H - STEP - e):
                return False
        cx0, cy0, cx1, cy1 = CAGE_OUTLINE
        if cx0 - r - FANOUT_CAGE < x < cx1 + r + FANOUT_CAGE and cy0 - r - FANOUT_CAGE < y < cy1 + r + FANOUT_CAGE:
            return False
        for hx, hy in HOLES:
            if math.hypot(x - hx, y - hy) < 2.6 + r:
                return False
        if r == vr:                       # a via position (not a stub sample)
            for a_, b_, dr in drills:
                if _seg_dist(x, y, a_, b_) < dr + FANOUT_VIA[1] / 2 + 0.25:
                    return False
        if net == "+3V3" and in2_is_gnd(x, y, 0.4):
            return False
        if r == vr and any(_rect_dist(x, y, m) < r + FANOUT_MARK_CLEAR for m in marks):
            return False                  # silkscreen over a via breaks a pin-1 mark up
        if r == vr and FANOUT_HOLE_CLEAR is not None:
            hr = FANOUT_VIA[1] / 2
            if any(p_.GetAttribute() == pcbnew.PAD_ATTRIB_SMD and _rect_dist(x, y, rect) < hr + FANOUT_HOLE_CLEAR
                   for _, rect, p_, _f in pads):
                return False
        for n, rect, _, f in pads:
            if n != net and _rect_dist(x, y, rect) < r + FANOUT_PAD_CLEAR.get(f.GetReference().rstrip("0123456789"), CLEAR):
                return False
            if n == net and _rect_dist(x, y, rect) < r + 0.05 and False:
                return False
        for n, a, b, hw in segs:
            if n != net and _seg_dist(x, y, a, b) < r + hw + CLEAR:
                return False
        for n, vx, vy, vrr in vias:
            if math.hypot(x - vx, y - vy) < r + vrr + (CLEAR if n != net else 0.15):
                return False
        return True

    def free_stub(net, a, b, hw):
        n_steps = max(2, int(math.hypot(b[0] - a[0], b[1] - a[1]) / 0.05))
        for i in range(n_steps + 1):
            x = a[0] + (b[0] - a[0]) * i / n_steps
            y = a[1] + (b[1] - a[1]) * i / n_steps
            if not free_point(net, x, y, hw):
                return False
        return True

    added = 0
    failed = []
    # U2 first, then by reference: the board's own footprint order changes from run to run, and
    # pads that compete for the same spot would otherwise get different vias each time
    order = sorted(board.GetFootprints(), key=lambda f: (f.GetReference() != "U2", f.GetReference()))
    for fp in order:
        if fp.GetReference().startswith(("J1", "J2", "H")):
            continue
        lay = B if fp.IsFlipped() else F
        c = fp.GetPosition()
        cx, cy = _mm(c.x) - ox, _mm(c.y) - oy
        for p in fp.Pads():
            net = p.GetNetname()
            if net not in PLANE_NETS or p.GetAttribute() != pcbnew.PAD_ATTRIB_SMD:
                continue
            if (fp.GetReference(), p.GetNumber()) in (("U2", "57"), ("U1", "69")) or \
                    (fp.GetReference(), p.GetNumber()) in FANOUT_SKIP:
                continue           # exposed pads: thermal vias in the footprint / route()
            pp = p.GetPosition()
            px, py = _mm(pp.x) - ox, _mm(pp.y) - oy
            if fp.GetReference() == "U2" and net == "GND" and min(abs(px - cx), abs(py - cy)) < 1.8:
                # strap straight inward to the exposed pad (GND) under the chip
                if abs(px - cx) > abs(py - cy):
                    end = (cx + math.copysign(1.9, px - cx), py)
                else:
                    end = (px, cy + math.copysign(1.9, py - cy))
                _track(board, mm, netinfo[net], lay, [(px, py), end], 0.2)
                segs.append((net, (px, py), end, 0.1))
                added += 1
                continue
            pp = p.GetPosition()
            px, py = _mm(pp.x) - ox, _mm(pp.y) - oy
            sx, sy = _mm(p.GetBoundingBox().GetWidth()), _mm(p.GetBoundingBox().GetHeight())
            # directions to try: away from the part centre first
            dx, dy = px - cx, py - cy
            fine = min(sx, sy) < 0.4          # IC pin: stub out of the pin row only, narrow
            if abs(dx) >= abs(dy):
                s = math.copysign(1, dx)
                dirs = [(s, 0), (s * 0.7071, 0.7071), (s * 0.7071, -0.7071)]
                if not fine:
                    dirs += [(0, 1), (0, -1), (-s, 0), (-s * 0.7071, 0.7071), (-s * 0.7071, -0.7071)]
            else:
                s = math.copysign(1, dy)
                dirs = [(0, s), (0.7071, s * 0.7071), (-0.7071, s * 0.7071)]
                if not fine:
                    dirs += [(1, 0), (-1, 0), (0, -s), (0.7071, -s * 0.7071), (-0.7071, -s * 0.7071)]
            hw = 0.1 if fine else 0.15
            done = False
            if fine and fp.GetReference() in ("U1", "U2"):
                # first choice for IC supply pins: a via under the package, inside the pin ring
                n = (math.copysign(1, dx), 0) if abs(dx) >= abs(dy) else (0, math.copysign(1, dy))
                inner = ((sx / 2) * -n[0], (sy / 2) * -n[1])
                for extra in (0.55, 0.7, 0.9):
                    sx0, sy0 = px + inner[0], py + inner[1]
                    vx, vy = sx0 - n[0] * extra, sy0 - n[1] * extra
                    if free_point(net, vx, vy, vr) and free_stub(net, (sx0 - n[0] * 0.05, sy0 - n[1] * 0.05), (vx, vy), hw):
                        _track(board, mm, netinfo[net], lay, [(px, py), (vx, vy)], hw * 2)
                        _via(board, mm, netinfo[net], vx, vy, *FANOUT_VIA)
                        segs.append((net, (px, py), (vx, vy), hw))
                        vias.append((net, vx, vy, vr))
                        added += 1
                        done = True
                        break
            for ddx, ddy in ([] if done else dirs):
                # leave the pad from its outer end
                ax = s_edge_x = (sx / 2) * (1 if ddx > 0 else -1 if ddx < 0 else 0)
                ay = (sy / 2) * (1 if ddy > 0 else -1 if ddy < 0 else 0)
                if fine:       # out of the row first, then the diagonal
                    ax, ay = ((sx / 2) * math.copysign(1, dx), 0) if abs(dx) >= abs(dy) else (0, (sy / 2) * math.copysign(1, dy))
                edge = 0
                for extra in (0.4, 0.5, 0.6, 0.8, 1.0, 1.3, 1.6, 2.0, 2.4, 2.8):
                    sx0, sy0 = px + ax, py + ay        # pad edge
                    vx, vy = sx0 + ddx * extra, sy0 + ddy * extra
                    if free_point(net, vx, vy, vr) and free_stub(net, (sx0 + ddx * 0.05, sy0 + ddy * 0.05), (vx, vy), hw):
                        _track(board, mm, netinfo[net], lay, [(px, py), (sx0, sy0), (vx, vy)], hw * 2)
                        _via(board, mm, netinfo[net], vx, vy, *FANOUT_VIA)
                        segs.append((net, (px, py), (vx, vy), hw))
                        vias.append((net, vx, vy, vr))
                        added += 1
                        done = True
                        break
                if done:
                    break
            if not done:
                failed.append(f"{fp.GetReference()}.{p.GetNumber()}")
    print(f"fan-out: {added} plane vias; no room for {failed}")


# ---------------------------------------------------------------------------
# Mirrored layout routing. The U2 / cage cluster and the U1 / USB-C cluster came over
# rotated 180 degrees (_rc, _ru), so the proven hand routes of the cage-right layout come
# over the same way; the PHY decoupling rows, the module supply's way out of the cage,
# U1's left-side escapes (CC sense, RGMII TX) and the cage / chassis outlines are drawn
# for this arrangement. Everything else is left to the autorouter.
# ---------------------------------------------------------------------------
def _pc(p):            # point of the U2 / cage cluster (old frame) -> board
    return (round(90 - p[0], 4), round(18 - p[1], 4))


def _pu(p):            # point of the U1 / USB-C cluster (old frame) -> board
    return (round(90 - p[0], 4), round(21 - p[1], 4))


def _pt(p):            # first-layout U2 coordinates -> board
    return _pc(t(*p))


# U1 escapes: (pad centre, via). Left side: CC sense pins go inward (they run under U1 to
# the USB side), TX alternates outward / inward; SCL in, SDA out; reset and BOOT0 inward.
# Bottom row (module control, UART): alternate pins inward / outward, as before.
U1_ESC_M = {
    19: ((67.06, 8.2), (66.25, 8.2)),     # TXCTL   out
    20: ((67.06, 8.6), (67.94, 8.6)),     # CC2_ADC in
    22: ((67.06, 9.4), (67.94, 9.4)),     # CC1_ADC in
    23: ((67.06, 9.8), (66.25, 9.8)),     # TXD0    out
    24: ((67.06, 10.2), (67.94, 10.2)),   # TXD1    in
    25: ((67.06, 10.6), (65.55, 10.6)),   # TXD2    out, one step further (TXD1 passes between)
    26: ((67.06, 11.0), (67.94, 11.0)),   # TXD3    in
    29: ((67.06, 12.2), (67.94, 12.2)),   # SCL     in
    30: ((67.06, 12.6), (66.25, 12.6)),   # SDA     out
    7: ((71.8, 7.06), (71.8, 7.94)),      # NRST    in (the crystal is above it)
    63: ((74.94, 9.8), (74.06, 9.8)),     # BOOT0   in (USB data below it)
}
for _k in range(37, 46):
    _x = round(67.8 + 0.4 * (_k - 35), 3)
    U1_ESC_M[_k] = ((_x, 14.94), (_x, 14.06 if _k % 2 else 16.05))
# U2 TX: staggered vias just above the TX pads (as before, rotated)
U2_TX_ESC_M = {k: ((54.25 - 0.5 * (k - 43), 4.462), (54.25 - 0.5 * (k - 43), round(8.4 - d, 3)))
               for k, d in ((50, 5.8), (51, 6.6), (54, 5.8), (55, 5.0), (56, 5.8))}

# module supply: VccT (pin 16) / VccR (pin 15) drop to B.Cu inside the cage, leave it
# left of its plastic peg, through the gap in its bottom wall (tails at x 32.0 / 37.0) and come up at the
# filter inductors L1 (VccT) / L2 (VccR) below
SUPPLY_M = {
    "/SFP port/SFP_VCCT": ([(39.5, 8.4), (37.7, 8.4)],
                           [(37.7, 8.4), (33.4, 12.7), (33.4, 18.45), (36.67, 18.45)],
                           [(36.67, 18.45), (36.67, 19.6)]),
    "/SFP port/SFP_VCCR": ([(39.5, 9.2), (37.9, 9.2)],
                           [(37.9, 9.2), (34.2, 12.9), (34.2, 17.65), (40.33, 17.65), (40.33, 17.95)],
                           [(40.33, 17.95), (40.33, 19.6)]),
}


def route(board, fps, netinfo, mm):            # noqa: F811  (mirrored layout)
    _pad_index(board, mm)
    N = lambda name: _net(netinfo, name)      # noqa: E731
    gnd, p3 = netinfo["GND"], netinfo["+3V3"]

    def tr(net, layer, pts, w):
        _track(board, mm, net, layer, pts, w)

    def via(net, p, d=0.45, drill=0.2):
        _via(board, mm, net, p[0], p[1], d, drill)

    # bridge PHY: pin stubs, internal 1V8 loop, local parts (rotated); new decoupling rows
    for i, (name, pts, w) in enumerate(PHY_F):
        if i not in (8, 14):                  # the old cap-cluster bars
            tr(N(name), F, [_pt(p) for p in pts], w)
    tr(N(V18), B, [_pt(p) for p in PHY_B[0][1]], 0.3)
    for name, x, y in PHY_VIAS:
        if (x, y) not in ((34.4, 40.28), (34.4, 42.48)):
            via(N(name), _pt((x, y)), 0.5)
    tr(N(V18), F, [(54.15, 13.645), (57.75, 13.645), (58.85, 13.645)], 0.4)   # C34-C35-C36-C41, TP5
    via(N(V18), (58.85, 13.645), 0.5)
    tr(N(V10), F, [(55.35, 15.845), (57.75, 15.845), (58.85, 15.845)], 0.4)   # C37-C38-C42, TP6
    via(N(V10), (58.85, 15.845), 0.5)
    tr(N(V10), B, [_pt((39.75, 38.15)), (54.5, 5.55), (54.5, 15.3), (55.05, 15.845), (58.85, 15.845)], 0.3)
    clk = N("PHY_CLK125")
    tr(clk, F, [_pc(p) for p in TP7_F], 0.18)
    via(clk, _pc(TP7_F[-1]))
    tr(p3, F, [_pc(p) for p in VDDO_F], 0.25)
    via(p3, _pc(VDDO_F[-1]), 0.5)
    # serial pairs and the cage's rear-row grounds (rotated)
    for name, (fan, bpath, stub) in SERIAL.items():
        net = N(name)
        fan, bpath, stub = ([_pc(p) for p in s] for s in (fan, bpath, stub))
        tr(net, F, fan, SGMII_W)
        via(net, fan[-1])
        tr(net, B, bpath, SGMII_W)
        via(net, bpath[-1])
        tr(net, F, stub, SGMII_W)
    for pin, (x, y) in J1_GND.items():
        via(gnd, _pc((x, y)))
        tr(gnd, F, [_pc((x, y)), _pc((JX - 4.1, y))], 0.3)
    for p in PAIR_GND_VIAS:
        via(gnd, _pc(p))
    for name, (stub, bpath, fstub) in SUPPLY_M.items():
        net = N(name)
        tr(net, F, stub, 0.4)
        via(net, stub[-1], 0.6, 0.3)
        tr(net, B, bpath, 0.4)
        via(net, bpath[-1], 0.6, 0.3)
        tr(net, F, fstub, 0.5)
    # IC supply pins to the cap placed against them
    for ref, (ic, pin, *_r) in NEAR.items():
        if ic != "U1" and ref not in ("R22", "R23"):
            continue
        ipad = [p for p in fps[ic].Pads() if p.GetNumber() == pin][0]
        cpad = [p for p in fps[ref].Pads() if p.GetNetname() == ipad.GetNetname()][0]
        ox, oy = pcbnew.ToMM(mm(0, 0).x), pcbnew.ToMM(mm(0, 0).y)
        a = (pcbnew.ToMM(ipad.GetPosition().x) - ox, pcbnew.ToMM(ipad.GetPosition().y) - oy)
        b = (pcbnew.ToMM(cpad.GetPosition().x) - ox, pcbnew.ToMM(cpad.GetPosition().y) - oy)
        tr(ipad.GetNet(), F, [a, b], 0.2)
    # U1: supply corners, VDDA via, VSSA and VSS straps (rotated / redrawn)
    for pts in U1_SUPPLY_F:
        tr(p3, F, [_pu(p) for p in pts], 0.2)
    vdda = N("VDDA")
    tr(vdda, F, [_pu((U1X + 1.6, U1Y + 3.9375)), _pu((U1X + 1.6, U1Y + 3.4)), _pu((U1X + 1.75, U1Y + 3.06))], 0.25)
    via(vdda, _pu((U1X + 1.75, U1Y + 3.06)))
    tr(gnd, F, [_pu((U1X + 1.2, U1Y + 3.9375)), _pu((U1X + 1.2, U1Y + 2.6))], 0.15)    # VSSA -> pad
    tr(gnd, F, [(67.06, 7.8), (68.3, 7.8), (68.65, 8.45)], 0.15)                       # VSS 18 -> pad
    # VIO 31 joined to VDD 32's cap (C13)
    tr(p3, F, [(67.06, 13.0), (66.75, 13.0), (66.5, 13.32)], 0.15)
    # PHY REG_IN cap C31: its ground pad is boxed in by the crystal tracks; up to C24's ground
    tr(gnd, F, [(57.2, 8.15), (57.3, 7.95), (57.3, 6.1), (57.75, 5.67), (58.1, 5.67)], 0.2)
    # pin-1 corner: VBAT 1, VDD 68 and VIO 67 joined at their pad ends, on to C15
    tr(p3, F, [(74.2, 7.06), (74.2, 7.46), (74.54, 7.8), (74.94, 7.8)], 0.2)
    tr(p3, F, [(74.94, 7.8), (75.4, 7.8), (75.68, 8.08), (76.15, 8.08)], 0.2)
    tr(p3, F, [(74.94, 8.2), (75.56, 8.2), (75.68, 8.08)], 0.2)
    for dx in (-1.6, 0, 1.6):
        for dy in (-1.6, 0, 1.6):
            via(gnd, (71.0 + dx, 11.0 + dy), 0.5)
    for ic, esc in (("U1", U1_ESC_M), ("U2", U2_TX_ESC_M)):
        for k, (a, b) in esc.items():
            net = [p for p in fps[ic].Pads() if p.GetNumber() == str(k)][0].GetNet()
            tr(net, F, [a, b], 0.15)
            via(net, b)
    # CC sense under U1 to the USB side: CC2 (upper pin) to R30 above the data lines,
    # CC1 (lower pin) to R29 below them; between the reset/VDDA vias and the pad's vias
    cc2, cc1 = N("CC2_ADC"), N("CC1_ADC")
    tr(cc2, B, [(67.94, 8.6), (68.12, 8.42), (76.4, 8.42), (78.07, 6.75), (80.3, 6.75)], 0.15)
    via(cc2, (80.3, 6.75))
    tr(cc2, F, [(80.3, 6.75), (80.3, 7.42)], 0.15)
    tr(cc1, B, [(67.94, 9.4), (68.44, 8.9), (75.55, 8.9), (75.95, 9.3), (75.95, 15.6), (79.9, 15.6)], 0.15)
    via(cc1, (79.9, 15.6))
    tr(cc1, F, [(79.9, 15.6), (79.9, 14.38)], 0.15)
    # PHY reset up between C32 and C33 to U2 pin 16, past its pull-down R14; C32 (1V8 for
    # pin 3) joins the 1V8 loop under U2 through its own via instead
    tr(N("PHY_NRST"), F, [(48.25, 12.34), (48.25, 12.9), (48.5, 13.15), (48.5, 15.5), (49.0, 16.0)], 0.15)
    tr(N(V18), F, [(47.95, 13.65), (47.75, 13.15)], 0.25)
    via(N(V18), (47.75, 13.15))
    tr(N(V18), B, [(47.75, 13.15), (47.95, 12.6), _pt((45.05, 32.48))], 0.3)
    # VDDA: the in-ring via drops into an In2 island under U1 (see zones); the filter's
    # output (FB1, C18, C19) reaches the island through one via beside them
    tr(vdda, F, [(75.55, 18.09), (74.45, 18.35), (73.78, 18.35)], 0.25)
    tr(vdda, F, [(73.78, 18.35), (73.78, 19.4)], 0.25)
    via(vdda, (74.45, 18.35))
    # +5V: U5's two outputs joined under the package, a via there, B.Cu down to the buck
    # input cap C2 and TP1; U3's EN tied to VIN under its body
    p5 = N("+5V")
    tr(p5, F, [(77.26, 18.25), (78.74, 18.25)], 0.3)
    via(p5, (78.0, 18.25), 0.5, 0.25)
    tr(p5, B, [(78.0, 18.25), (77.5, 18.75), (77.5, 24.4), (79.3, 26.2), (80.9, 26.2)], 0.5)
    tr(p5, B, [(77.5, 24.4), (75.9, 26.0), (75.0, 26.0)], 0.4)
    via(p5, (80.9, 26.2), 0.6, 0.3)
    tr(p5, F, [(80.9, 26.2), (81.65, 26.3)], 0.5)
    tr(p5, F, [(82.64, 24.45), (82.64, 25.35), (81.65, 26.3)], 0.5)
    tr(p5, F, [(80.36, 22.55), (81.25, 22.55), (81.25, 23.95), (81.75, 24.45), (82.64, 24.45)], 0.3)
    tr(gnd, F, [(77.26, 17.25), (78.74, 17.25)], 0.3)        # U5 GND 5-4 under its body
    # supply inputs, full width: USB-C VBUS (lower pad) past C44 into U5 pin 3; the
    # Flipper's 5 V from U5 pin 6 down to C1, where the long run from the header arrives
    vb = N("/USB-C/VBUS")
    tr(vb, F, [(82.31, 12.85), (81.2, 12.85), (81.0, 13.05), (81.0, 16.6), (80.5, 17.23)], 0.5)
    tr(vb, F, [(80.5, 17.23), (79.6, 17.75), (78.74, 17.75)], 0.3)
    tr(N("FZ_5V"), F, [(77.26, 17.75), (76.45, 17.75), (76.45, 19.87)], 0.3)
    tr(vb, F, [(77.8, 14.38), (77.8, 16.2), (80.8, 16.2), (81.0, 16.4)], 0.2)       # VBUS divider (R26)
    # TX clock: U1 pin 16 up and over pin 17 to its source resistor R21
    tr(N("U1_TXC"), F, [(68.2, 7.06), (68.2, 6.4), (67.6, 5.8), (65.51, 5.8)], 0.18)
    tr(gnd, F, [(78.5, 20.09), (78.6, 19.3), (78.74, 18.75)], 0.25)   # R2 (feedback) GND to U5 pin 5
    tr(gnd, F, [(82.64, 23.5), (81.95, 23.5)], 0.3)          # U3 GND: via under its body
    via(gnd, (81.95, 23.5))


CAGE_OUTLINE = (0.0, JY - 8.125, 42.3, JY + 8.125)              # noqa: F811
CAGE_INNER = [(26.8, JY - 6.125), (41.3, JY - 6.125), (41.3, JY + 6.125), (26.8, JY + 6.125)]   # noqa: F811
CHASSIS_POUR = [(0.0, JY - 8.125), (42.3, JY - 8.125), (42.3, JY + 8.125), (6.7, JY + 8.125),    # noqa: F811
                (6.7, 18.1), (4.5, 18.1), (4.5, JY + 8.125), (0.0, JY + 8.125)]
IN2_GND_ISLAND = (40.3, 4.6, 46.7, 12.3)                         # noqa: F811

# VDDA island on In2 (the +3V3 plane yields to it): U1's interior, a tab up to the VDDA
# via, a strip down past the bottom pins to the filter's via
VDDA_ISLAND = [(68.35, 8.15), (68.9, 8.15), (68.9, 7.6), (69.6, 7.6), (69.6, 8.15), (73.65, 8.15),
               (73.65, 13.85), (72.9, 13.85), (72.9, 17.7), (74.9, 17.7), (74.9, 18.9), (71.95, 18.9),
               (71.95, 13.85), (68.35, 13.85)]
_zones_rotated = zones


def zones(board, netinfo, mm):            # noqa: F811
    _zones_rotated(board, netinfo, mm)
    _zone(board, mm, _net(netinfo, "VDDA"), IN2, VDDA_ISLAND, priority=1)
