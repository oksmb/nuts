"""Rev C PCB placement, hand routing, fan-out, and planes (direct board coordinates).

Clean cage-right, USB-C-left 90 x 30 mm 4-layer layout (JLC04161H-7628):
  - SFP+ cage J1 at top-right (y = 0.875..17.125, CDY = 0), leaving a full 10.3 mm strip below.
  - USB-C J4 on left edge, ESD U6 straight behind it, 5 RGB LEDs D1-D5 + 0402 caps along top-left.
  - Power OR-ing U5 + 3.3 V buck U3/L3/C3 cleanly in bottom-left with direct F.Cu L3->C3 pour
    and parallel power/ground vias.
  - CH32V307 U1 (rot 90) and YT8531SH U2 (rot 270) aligned with U2Y = U1Y + 1.0 mm so RGMII
    TXD0..3 run dead-straight on F.Cu, all 14 RGMII traces have 0 vias and 45-degree chamfers,
    C19 sits right at U1 pin 13 (VDDA), and R21/R22 sit near their clock sources.
  - SGMII pairs run ~12-16 mm from U2 to J1 over an In2 GND island (SERIAL_ISLAND) with GND
    stitching vias at every transition.
  - Module supply switch U4 (TPS2553), L1/L2 filters, R5-R10 (0402), R17-R18 (0402), and
    R16/C43 (0402) sit spaciously in the 10.3 mm strip below the cage.
  - 4-pin SWD pads J3 and bottom test pads TP1-TP16 sit in open B.Cu zones clear of vias/tails.
"""
import math
import pcbnew

from gen_pcb import FOOT, H, NOTCH, PIN1_X, PIN_ROW, STEP, W  # noqa: F401
import layout as _L  # used only for read-only silk_marks helper

PLACEMENT_ONLY = False
DNP = set()

# Layer shorthands
F, B, IN1, IN2 = pcbnew.F_Cu, pcbnew.B_Cu, pcbnew.In1_Cu, pcbnew.In2_Cu

# Track widths and via geometries (all drills >= 0.30 mm for JLCPCB standard 4-layer pricing)
RG_W = 0.18
SGMII_W = 0.15
VIA = (0.60, 0.30)
VIA_S = (0.50, 0.30)

# Layout-rule parameters checked by drc.py and autoroute.py
JX, JY = 54.60, 9.00
CAGE = (47.70, 0.875, 90.00, 17.125)
CAGE_INNER = [(48.70, 2.875), (63.20, 2.875), (63.20, 15.125), (48.70, 15.125)]
CHASSIS = "/SFP port/CHASSIS"
CHASSIS_POUR = [
    (47.70, 0.875), (90.00, 0.875), (90.00, 17.125),
    (84.20, 17.125), (84.20, 18.85), (80.90, 18.85), (80.90, 17.125),
    (47.70, 17.125),
]
TP_CLEAR = 0.35
MARK_CLEAR = 0.15
ROUTE_PAD_GROW = {"TP": 0.22}
ROUTE_MARK_CLEAR = 0.22

# Board anchors
U1X, U1Y = 20.20, 9.80
U2X, U2Y = 36.20, 10.80


def hdr(n):
    return PIN1_X + 2.54 * (n - 1) + (17.78 - 2.54 if n >= 9 else 0)


# ---------------------------------------------------------------------------
# Direct-coordinate placement (x, y, rotation deg CCW)
# ---------------------------------------------------------------------------
PLACE = {
    # Connectors & main ICs
    "J1": (JX, JY, 180),
    "J2": (PIN1_X, PIN_ROW, 0),
    "J4": (3.65, 10.60, 270),
    "U1": (U1X, U1Y, 90),
    "U2": (U2X, U2Y, 270),

    # 5 RGB LEDs along top-left + dedicated 0402 100 nF decoupling caps below each
    "D1": (7.50, 2.15, 180), "C36": (7.50, 4.05, 0),
    "D2": (11.30, 2.15, 180), "C37": (11.30, 4.05, 0),
    "D3": (15.10, 2.15, 180), "C46": (15.10, 4.05, 0),
    "D4": (18.90, 2.15, 180), "C47": (18.90, 4.05, 0),
    "D5": (22.70, 2.15, 180), "C48": (22.70, 4.05, 0),

    # USB-C ESD + CC/VBUS sense passives (0402)
    "U6": (11.80, 10.60, 180),
    "R24": (10.10, 7.60, 90),    # 5.1k CC1
    "R29": (11.40, 7.60, 90),    # 1k CC1_ADC
    "R26": (12.70, 7.60, 270),   # 10k VBUS (top) -> VBUS_DET (bottom)
    "R27": (14.00, 7.60, 90),    # 20k VBUS_DET -> GND
    "R25": (10.50, 13.60, 270),  # 5.1k CC2
    "R30": (11.90, 13.60, 270),  # 1k CC2_ADC

    # Bottom-left power corner: OR-ing U5 + 3.3 V buck U3/L3/C3
    "C44": (3.80, 18.20, 270),   # 4.7u 0603 VBUS
    "U5": (6.80, 18.20, 0),      # LM66200 OR-ing
    "C1": (9.10, 18.20, 90),     # 1u 0402 FZ_5V (pad 1 bottom)
    "C3": (1.85, 23.30, 270),    # 22u 0805 +3V3 output bulk
    "L3": (4.95, 23.30, 180),    # 2.2uH 1008 buck inductor
    "U3": (9.15, 22.40, 0),      # TLV62569 3.3 V buck
    "C2": (12.60, 22.60, 270),   # 10u 0603 +5V input bulk (clears J2)
    "R1": (12.00, 20.10, 270),   # 100k 0402 FB upper
    "R2": (13.30, 20.10, 90),    # 22k 0402 FB lower (pad 1 bottom)
    "C4": (12.00, 17.80, 0),     # 30p 0603 FB feedforward

    # U1 crystal, decoupling, VDDA filter, reset/boot straps
    "C15": (14.30, 12.80, 180),  # 100n 0402 U1 pins 67-68
    "C14": (14.50, 5.70, 180),   # 100n 0402 U1 pins 50-51
    "C13": (26.00, 7.45, 0),     # 100n 0402 U1 pins 31-32
    "R13": (26.40, 8.90, 0),     # 10k 0402 BOOT1
    "C12": (26.00, 13.70, 0),    # 100n 0402 U1 pin 17
    "C19": (21.60, 15.45, 270),  # 100n 0402 VDDA right at U1 pin 13
    "Y1": (16.60, 18.20, 270),   # 25 MHz MCU crystal (XI top-left, XO bottom-right)
    "C22": (14.30, 16.60, 90),   # 33p 0402 MCU_XI (pad 1 bottom/near XI)
    "C23": (16.60, 21.30, 180),  # 33p 0402 MCU_XO (pad 1 right/near XO)
    "R12": (21.30, 22.80, 270),  # 10k 0402 BOOT0
    "R11": (23.80, 22.80, 270),  # 10k 0402 NRST pull-up
    "C21": (25.20, 22.80, 270),  # 100n 0402 NRST cap
    "FB1": (28.20, 21.40, 0),    # 120R 0603 VDDA ferrite
    "C18": (30.60, 21.70, 270),  # 1u 0402 VDDA bulk (shifted 0.3 mm down for clean F.Cu bridge above!)
    "C17": (28.20, 23.20, 0),    # 10u 0603 +3V3 MCU bulk

    # Between U1 and U2: management + RGMII TX clock resistor + U2 pin 22 cap
    "R14": (28.80, 6.20, 0),     # 10k 0402 PHY_NRST pull-down
    "R4": (28.80, 7.60, 0),      # 1.5k 0402 PHY_MDIO pull-up
    "R21": (27.70, 12.50, 0),    # 22R 0603 TX_CLK source termination
    "C34": (31.20, 13.50, 180),  # 100n 0402 PHY_1V1 at U2 pin 22

    # U2 top decoupling row (0402) + RBIAS + crystal Y2
    "C27": (33.80, 5.70, 90),    # 100n 0402 +3V3 pin 12
    "C32": (35.20, 5.70, 90),    # 100n 0402 PHY_1V1 pin 9
    "C31": (37.20, 5.70, 90),    # 100n 0402 PHY_1V1 pin 4
    "C26": (38.50, 5.60, 270),   # 100n 0402 +3V3 pin 1 (2.73 mm from pin 1, via at y=4.35 clears U2 mark!)
    "R3": (39.95, 5.10, 90),     # 2.49k 1% 0603 PHY_RBIAS pin 48 (clears U2 top y=7.125!)
    "C33": (41.30, 5.20, 90),    # 100n 0402 PHY_1V1 pin 47
    "Y2": (44.30, 7.60, 0),      # 25 MHz PHY crystal
    "C25": (43.30, 4.50, 0),     # 33p 0402 PHY_XTAL2
    "C24": (45.60, 4.50, 0),     # 33p 0402 PHY_XTAL1

    # U2 bottom power cluster (1.1 V switcher + 3.3 V bulk + RX_CLK resistor + straps)
    "R22": (33.60, 19.60, 180),  # 22R 0603 RX_CLK source termination
    "C30": (36.50, 15.65, 270),  # 100n 0402 +3V3 pins 29-31 (pad 1 top, clear of U2_RXC & L4!)
    "L4": (39.40, 16.00, 0),     # 2.2uH 1008 PHY 1.1 V inductor
    "C41": (43.80, 16.00, 0),    # 10u 0603 PHY_1V1 output bulk
    "C40": (37.20, 18.80, 0),    # 10u 0603 +3V3 switcher input bulk
    "C35": (37.20, 20.60, 0),    # 4.7u 0603 +3V3 bulk
    "C28": (36.00, 22.20, 0),    # 100n 0402 +3V3
    "C29": (38.30, 22.20, 180),  # 100n 0402 +3V3 (pad 2 GND left beside C28.2, pad 1 +3V3 right!)
    "R31": (43.20, 18.40, 0),    # 4.7k 0402 PHY_LED0 strap
    "R32": (43.20, 19.80, 0),    # 4.7k 0402 PHY_LED1 strap

    # Spacious 10.3 mm strip below SFP+ cage: filters, TPS2553, pull-ups, UART, chassis RC
    "L2": (49.50, 19.85, 0),     # 4.7uH 1008 SFP_VCCR filter
    "L1": (54.80, 19.85, 180),   # 4.7uH 1008 SFP_VCCT filter
    "C11": (47.20, 22.00, 180),  # 100n 0402 SFP_VCCR (pad 1 right)
    "C8": (50.20, 22.00, 0),     # 10u 0603 SFP_VCCR
    "C10": (53.40, 22.00, 180),  # 100n 0402 SFP_VCCT (pad 1 right, pad 2 GND facing C8.2!)
    "C38": (56.40, 22.00, 0),    # 10u 0603 SFP_VCCT
    "C5": (58.20, 19.20, 0),     # 1u 0402 U4 +3V3 input
    "R15": (58.20, 20.60, 180),  # 10k 0402 SFP_PWR_EN pull-down (pad 1 facing U4.3!)
    "U4": (61.50, 20.60, 0),     # TPS2553DBV SFP power switch
    "C9": (64.80, 19.20, 0),     # 100n 0402 SFP_3V3 output
    "R19": (64.80, 20.60, 0),    # 20k 0402 U4 ILIM (pad 1 facing U4.5!)
    "R20": (64.80, 21.90, 180),  # 10k 0402 SFP_FAULT pull-up (pad 2 facing U4.4!)
    "C7": (67.80, 22.20, 0),     # 22u 0805 SFP_3V3 output bulk
    "R10": (70.00, 19.30, 270),  # 4.7k 0402 SFP_TX_FAULT pull-up (ordered to match J1 Door 2/3!)
    "R7": (71.40, 19.30, 270),   # 4.7k 0402 SFP_TX_DISABLE pull-up
    "R6": (72.80, 19.30, 270),   # 4.7k 0402 SFP_SDA pull-up
    "R5": (74.20, 19.30, 270),   # 4.7k 0402 SFP_SCL pull-up
    "R8": (75.60, 19.30, 270),   # 4.7k 0402 SFP_MOD_ABS pull-up (+3V3)
    "R9": (77.40, 19.30, 270),   # 4.7k 0402 SFP_RX_LOS pull-up
    "R18": (hdr(13), 23.80, 0),  # 1k 0402 FZ_TX -> MCU_TX (horizontal: clears C10 & J2)
    "R17": (hdr(14), 23.80, 0),  # 1k 0402 FZ_RX -> MCU_RX (horizontal: clears C38 & J2)
    "R16": (81.80, 19.20, 270),  # 1M 0402 CHASSIS -> GND
    "C43": (83.30, 19.20, 270),  # 1n 0402 CHASSIS -> GND
}

BOTTOM = {
    "J3": (70.50, 24.50, 180),   # 4-pin SWD bottom-right outside cage (pads x=70.50..78.12)
    "TP1": (11.60, 19.80, 0),    # +5V
    "TP2": (38.00, 25.55, 0),    # +3V3 (in Flipper center notch, opens B.Cu lane at y=24.15!)
    "TP4": (40.50, 25.55, 0),    # GND  (in Flipper center notch)
    "TP5": (40.20, 18.60, 0),    # PHY_1V1
    "TP8": (26.40, 1.85, 0),     # PHY_NRST (1.25 mm from top edge, opens wide lane below!)
    "TP9": (28.80, 1.85, 0),     # PHY_MDC
    "TP10": (31.20, 1.85, 0),    # PHY_MDIO
    "TP15": (30.50, 25.55, 0),   # GND  (in Flipper center notch)
    "TP14": (33.00, 25.55, 0),   # GND  (in Flipper center notch)
    "TP16": (35.50, 25.55, 0),   # GND  (in Flipper center notch)
    "TP3": (63.80, 19.50, 0),    # SFP_3V3 (directly under C9/SFP_3V3 bar, clear of B.Cu bus!)
    "TP11": (82.40, 21.80, 0),   # GND
    "TP12": (82.40, 24.50, 0),   # SFP_SDA
    "TP13": (84.60, 24.50, 0),   # SFP_SCL
}

HOLES = [(2.90, 2.75), (86.60, 23.50)]
# JLCPCB Economic PCBA tooling holes (1.152 mm NPTH, 0.148 mm mask expansion); TH2 flipped to B.Cu under J1 front keep-out
TOOLING_HOLES = [(2.00, 20.20, False), (86.80, 3.30, True), (87.40, 19.60, False)]

# ---------------------------------------------------------------------------
# In2 plane islands (mutually exclusive polygons cut out of the +3V3 plane)
# ---------------------------------------------------------------------------
WHOLE = [(-1, -1), (W + 1, -1), (W + 1, H + 1), (-1, H + 1)]

# GND island on In2 covering ALL B.Cu stretches of SGMII RD/TD (with >= 0.8 mm margin)
SERIAL_ISLAND = [
    (39.20, 5.20), (50.60, 5.20), (50.60, 13.80), (39.20, 13.80),
]

# PHY_1V1 island on In2 under U2: wide 1.0 mm left wing bypassing U2's 4x4 thermal vias + top-right arm to C33 (U2 pin 47)!
V11_ISLAND = [
    (30.40, 11.60), (32.80, 11.60), (32.80, 6.60), (34.40, 6.60), (34.40, 2.50),
    (42.35, 2.50), (42.35, 3.75), (37.60, 3.75), (37.60, 6.60), (38.80, 6.60),
    (38.80, 14.30), (42.80, 14.30), (42.80, 19.60), (39.40, 19.60),
    (39.40, 17.50), (37.20, 17.50), (37.20, 14.30), (30.40, 14.30),
]

# VDDA island on In2 under U1 pin 13 -> down to FB1/C18 (stays below y=18.8 under TP2/TP4!)
VDDA_ISLAND = [
    (21.00, 12.10), (22.60, 12.10), (22.60, 19.20), (31.50, 19.20),
    (31.50, 22.30), (27.30, 22.30), (27.30, 20.60), (21.00, 20.60),
]

# Keepouts shown ONLY to Freerouting (not kept on board)
ROUTE_KEEPOUTS = [
    # Keep autorouter out of the F.Cu RGMII corridor between U1 and U2 (starts at y=9.65 so U2.15 PHY_MDIO is open!)
    ("F.Cu", [(19.0, 14.2), (24.5, 14.2), (24.5, 9.65), (32.9, 9.65), (32.9, 14.2), (35.5, 14.2),
              (35.5, 20.0), (19.0, 20.0)]),
    # Keep autorouter out of SGMII corridor on F.Cu and B.Cu
    ("F.Cu", [(39.0, 10.4), (48.0, 10.4), (48.0, 13.5), (39.0, 13.5)]),
    ("B.Cu", [(39.4, 5.5), (50.2, 5.5), (50.2, 13.4), (39.4, 13.4)]),
]


def _in_poly(x, y, poly):
    c = False
    for i in range(len(poly)):
        (x1, y1), (x2, y2) = poly[i], poly[(i + 1) % len(poly)]
        if (y1 > y) != (y2 > y) and x < x1 + (y - y1) * (x2 - x1) / (y2 - y1):
            c = not c
    return c


def _near_poly(x, y, poly, margin):
    if _in_poly(x, y, poly):
        return True
    if margin <= 0:
        return False
    for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1), (0.71, 0.71), (-0.71, 0.71), (0.71, -0.71), (-0.71, -0.71)):
        if _in_poly(x + dx * margin, y + dy * margin, poly):
            return True
    return False


def in2_is_gnd(x, y, margin=0.0):
    """Used by drc.py to verify fast B.Cu traces lie strictly over In2 GND."""
    return _near_poly(x, y, SERIAL_ISLAND, margin)


def _in2_not_3v3(x, y, margin=0.40):
    return (
        _near_poly(x, y, SERIAL_ISLAND, margin)
        or _near_poly(x, y, V11_ISLAND, margin)
        or _near_poly(x, y, VDDA_ISLAND, margin)
    )


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------
def _mm(v):
    return pcbnew.ToMM(v)


def _net(netinfo, name):
    if name in netinfo:
        return netinfo[name]
    hits = [n for k, n in netinfo.items() if k.endswith("/" + name)]
    assert len(hits) == 1, f"ambiguous/missing net {name}: {hits}"
    return hits[0]


def _pad_pos(fp, num, mm):
    ox, oy = _mm(mm(0, 0).x), _mm(mm(0, 0).y)
    for p in fp.Pads():
        if p.GetNumber() == str(num):
            c = p.GetPosition()
            return (_mm(c.x) - ox, _mm(c.y) - oy)
    raise KeyError(f"{fp.GetReference()} pad {num}")


PAD_INDEX = []


def _build_pad_index(board, mm):
    ox, oy = _mm(mm(0, 0).x), _mm(mm(0, 0).y)
    PAD_INDEX.clear()
    for fp in board.GetFootprints():
        for p in fp.Pads():
            bb, c = p.GetBoundingBox(), p.GetPosition()
            PAD_INDEX.append((
                p.GetNetname(),
                _mm(bb.GetX()) - ox, _mm(bb.GetY()) - oy,
                _mm(bb.GetRight()) - ox, _mm(bb.GetBottom()) - oy,
                _mm(c.x) - ox, _mm(c.y) - oy,
                p.GetLayerSet(),
            ))


def _snap(netname, layer, pts):
    pts = list(pts)
    for idx in (0, -1):
        x, y = pts[idx]
        for n, x0, y0, x1, y1, cx, cy, ls in PAD_INDEX:
            if n == netname and ls.Contains(layer) and x0 - 0.02 <= x <= x1 + 0.02 and y0 - 0.02 <= y <= y1 + 0.02:
                if abs(cx - x) > 1e-4 or abs(cy - y) > 1e-4:
                    if idx == 0:
                        pts.insert(0, (cx, cy))
                    else:
                        pts.append((cx, cy))
                break
    return pts


def _track(board, mm, net, layer, pts, w):
    pts = _snap(net.GetNetname(), layer, pts)
    for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
        if math.hypot(x1 - x0, y1 - y0) < 1e-4:
            continue
        t = pcbnew.PCB_TRACK(board)
        t.SetStart(mm(x0, y0))
        t.SetEnd(mm(x1, y1))
        t.SetWidth(pcbnew.FromMM(w))
        t.SetLayer(layer)
        t.SetNet(net)
        t.SetLocked(True)
        board.Add(t)


def _via(board, mm, net, x, y, d=VIA[0], drill=VIA[1]):
    v = pcbnew.PCB_VIA(board)
    v.SetPosition(mm(x, y))
    v.SetWidth(pcbnew.FromMM(d))
    v.SetDrill(pcbnew.FromMM(drill))
    v.SetNet(net)
    v.SetLocked(True)
    board.Add(v)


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
    z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    board.Add(z)
    return z


# ---------------------------------------------------------------------------
# Placement + Silkscreen
# ---------------------------------------------------------------------------
TP_NAMES = {
    "+5V": "5V", "+3V3": "3V3", "SFP_3V3": "SFP3V3", "GND": "GND", "PHY_1V1": "1V1",
    "PHY_NRST": "RST", "PHY_MDC": "MDC", "PHY_MDIO": "MDIO", "SFP_SDA": "SDA", "SFP_SCL": "SCL",
}


def _place_refs(board, fps, mm):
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
        gi = fp.GraphicalItems()
        for i in range(len(gi)):
            g = gi[i].Cast()
            if g.GetLayer() in obstacles:
                obstacles[g.GetLayer()].append((fp.GetReference(), rect(g.GetBoundingBox(), 0.15)))
    order = sorted(fps.values(), key=lambda f: -_mm(f.GetCourtyard(pcbnew.F_CrtYd).BBox().GetWidth() or 1))
    for fp in order:
        ref = fp.Reference()
        if ref.GetLayer() not in (pcbnew.F_SilkS, pcbnew.B_SilkS) or not ref.IsVisible():
            continue
        silk = ref.GetLayer()
        ref.SetTextSize(pcbnew.VECTOR2I(pcbnew.FromMM(0.8), pcbnew.FromMM(0.8)))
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
            if r[0] < 0.5 or r[1] < 0.5 or r[2] > W - 0.5 or r[3] > low - 0.5:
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


def _tp_and_rev_labels(board, mm):
    # Keep all silkscreen text >= 0.80 mm height / 0.15 mm thickness; stagger crowded pads vertically/horizontally
    tp_nudge = {"TP8": (-0.25, 1.15), "TP9": (0.0, 2.05), "TP10": (0.45, 1.15),
                "TP12": (-0.30, 1.15), "TP13": (0.30, 1.15),
                "TP15": (-0.20, 1.15), "TP14": (0.0, 1.15), "TP16": (0.0, 1.15),
                "TP2": (0.0, 1.15), "TP4": (0.20, 1.15)}
    for fp in board.GetFootprints():
        ref = fp.GetReference()
        if not ref.startswith("TP"):
            continue
        q = list(fp.Pads())[0]
        short = q.GetNetname().split("/")[-1]
        label = TP_NAMES.get(short, short)
        p = q.GetPosition()
        dx, dy = tp_nudge.get(ref, (0.0, 1.15))
        t = pcbnew.PCB_TEXT(board)
        t.SetText(label)
        t.SetLayer(pcbnew.B_SilkS)
        t.SetTextSize(pcbnew.VECTOR2I(pcbnew.FromMM(0.80), pcbnew.FromMM(0.80)))
        t.SetTextThickness(pcbnew.FromMM(0.15))
        t.SetMirrored(True)
        t.SetPosition(pcbnew.VECTOR2I(p.x + pcbnew.FromMM(dx), p.y + pcbnew.FromMM(dy)))
        board.Add(t)
    # Board revision label on bottom silkscreen under front of SFP cage
    t = pcbnew.PCB_TEXT(board)
    t.SetText("NUTS REV C\n2026-12")
    t.SetLayer(pcbnew.B_SilkS)
    t.SetTextSize(pcbnew.VECTOR2I(pcbnew.FromMM(1.2), pcbnew.FromMM(1.2)))
    t.SetTextThickness(pcbnew.FromMM(0.20))
    t.SetMirrored(True)
    t.SetPosition(mm(75.80, 5.20))
    board.Add(t)


def place(board, fps, mm):
    missing = set(fps) - set(PLACE) - set(BOTTOM)
    assert not missing, f"unplaced footprints: {sorted(missing)}"
    for ref, (x, y, rot) in PLACE.items():
        fp = fps[ref]
        fp.SetPosition(mm(x, y))
        fp.SetOrientationDegrees(rot)
    for ref, (x, y, rot) in BOTTOM.items():
        fp = fps[ref]
        fp.SetPosition(mm(x, y))
        fp.SetOrientationDegrees(rot)
        fp.SetLayerAndFlip(pcbnew.B_Cu)
    for ref in ("J2", "J4"):
        for p in fps[ref].Pads():
            if p.GetNetname() == "GND" and p.GetAttribute() == pcbnew.PAD_ATTRIB_PTH:
                p.SetLocalZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
    for p in fps["U2"].Pads():
        if p.GetNumber() == "49":
            p.SetLocalZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
    for ref, fp in fps.items():
        if ref[0] in "RC" or ref.startswith(("FB", "TP", "D")):
            fp.Reference().SetLayer(pcbnew.B_Fab if fp.IsFlipped() else pcbnew.F_Fab)
    _place_refs(board, fps, mm)
    # Clean custom ref positions for U3 (clear of J2 box & pin-1 dot) and J3 (above SWD warning)
    fps["U3"].Reference().SetPosition(mm(7.45, 20.45))
    fps["U3"].Reference().SetTextAngleDegrees(0)
    fps["J3"].Reference().SetPosition(mm(74.31, 19.90))
    fps["J3"].Reference().SetTextAngleDegrees(0)
    for i, (x, y) in enumerate(HOLES):
        fp = pcbnew.FootprintLoad("/usr/share/kicad/footprints/MountingHole.pretty", "MountingHole_2.2mm_M2")
        fp.SetReference(f"H{i + 1}")
        fp.Reference().SetVisible(False)
        fp.SetPosition(mm(x, y))
        fp.SetAttributes(fp.GetAttributes() | pcbnew.FP_BOARD_ONLY | pcbnew.FP_EXCLUDE_FROM_BOM |
                         pcbnew.FP_EXCLUDE_FROM_POS_FILES)
        board.Add(fp)
    import os
    pretty = os.path.join(os.path.dirname(os.path.abspath(__file__)), "nuts.pretty")
    for i, (x, y, flip) in enumerate(TOOLING_HOLES):
        fp = pcbnew.FootprintLoad(pretty, "JLCPCB_ToolingHole_1.152mm")
        fp.SetReference(f"TH{i + 1}")
        fp.Reference().SetVisible(False)
        fp.SetPosition(mm(x, y))
        fp.SetAttributes(fp.GetAttributes() | pcbnew.FP_BOARD_ONLY | pcbnew.FP_EXCLUDE_FROM_BOM |
                         pcbnew.FP_EXCLUDE_FROM_POS_FILES)
        board.Add(fp)
        if flip:
            fp.SetLayerAndFlip(pcbnew.B_Cu)
    _tp_and_rev_labels(board, mm)


# ---------------------------------------------------------------------------
# Hand-routed critical nets (locked before autorouting)
# ---------------------------------------------------------------------------
def route(board, fps, netinfo, mm):
    _build_pad_index(board, mm)
    N = lambda name: _net(netinfo, name)  # noqa: E731
    gnd, p3 = netinfo["GND"], netinfo["+3V3"]

    def tr(net, layer, pts, w):
        _track(board, mm, net, layer, pts, w)

    def via(net, p, d=VIA[0], drill=VIA[1]):
        _via(board, mm, net, p[0], p[1], d, drill)

    def pad(ref, pin):
        return _pad_pos(fps[ref], pin, mm)

    # =========================================================================
    # 1. RGMII (ALL 14 lines on F.Cu, ZERO vias, 45-degree chamfers)
    # =========================================================================
    # Dead-straight TXD3..0 (U2Y = U1Y + 1.0 -> exact same Y!)
    for name, u1p, u2p in (
        ("RGMII_TXD3", 26, 16),
        ("RGMII_TXD2", 25, 17),
        ("RGMII_TXD1", 24, 18),
        ("RGMII_TXD0", 23, 19),
    ):
        tr(N(name), F, [pad("U1", u1p), pad("U2", u2p)], RG_W)

    # TX_CTL: U1 pin 19 (24.138, 12.60) -> 45-deg up to y=11.40 -> U2 pin 20 (33.25, 11.40)
    p_txctl1, p_txctl2 = pad("U1", 19), pad("U2", 20)
    tr(N("RGMII_TXCTL"), F, [p_txctl1, (24.90, 12.60), (26.10, 11.40), p_txctl2], RG_W)

    # TX_CLK: U1 pin 16 (23.00, 13.738) -> R21 (26.875, 12.10 -> 28.525, 12.10) -> U2 pin 21 (33.25, 11.80)
    # Wait: U1 pin 16 goes down slightly, right under C12? No: R21 is at (27.7, 12.10) ABOVE C12 (26.0, 13.7)!
    # Let's route U1 pin 16 down to y=14.45, right under C12, then up to R21? Better:
    # U1 pin 16 (23.0, 13.738) -> down to 14.35, right to 24.45, up-right 45 deg between C12 and U1 to R21!
    # Check C12 (26.0, 13.70): pad 1 at (25.52, 13.70) size 0.56x0.62 -> x=[25.24, 25.80], y=[13.39, 14.01].
    # Even cleaner: R21 is right below U1 pin 16? No, U1_TXC goes:
    # (23.0, 13.738) -> (23.0, 14.35) -> (24.30, 14.35) -> (26.55, 12.10) -> R21.1 (26.875, 12.10)
    # Check distance from segment (24.30, 14.35)-(26.55, 12.10) to C12 pad 1 corner (25.24, 13.39):
    # At x=25.24, line y = 14.35 - 0.94 = 13.41 -> too close!
    # So go RIGHT under C12 (y=14.65) -> up at x=27.2? Wait: RXD3/RXD2 also cross below!
    # Better: swap C12 and R21! Place C12 ABOVE U1_TXC? No, C12 is at (26.0, 13.70) and R21 at (27.7, 12.10):
    # Wait: RGMII_TXCTL is at (24.90, 12.60)->(26.10, 11.40). That leaves a triangle BELOW TXCTL:
    # (24.14, 12.60)..(26.875, 12.10)! Let's route U1 pin 16 -> (23.0, 14.35) -> (23.5, 14.85) ->
    # (27.2, 14.85)? No, C12 is for U1 pin 17 (23.4, 13.738)!
    # If U1 pin 17 (23.4, 13.738) goes RIGHT to C12 (26.0, 13.70) at y=13.70, it crosses U1_TXC!
    # Let's keep U1_TXC strictly INSIDE C12 (closer to U1) or C12 at (25.0, 12.8) and R21 at (28.0, 14.2)!
    # Actually: U1 pin 17 (+3V3) is to the RIGHT of U1 pin 16 (U1_TXC)!
    # So U1 pin 17 connects straight to C12 (26.0, 13.70) at y=13.70, while U1_TXC goes BELOW C12:
    # Wait: let's route U1_TXC cleanly around C12's bottom OR put C12 above R21?
    # Look at U1 bottom-right pins: 14=RXD2 (22.2), 15=RXD3 (22.6), 16=TXC (23.0), 17=+3V3 (23.4).
    # From inside out going down-right:
    #   17 (+3V3, x=23.4) goes straight RIGHT-DOWN to C12 (26.0, 13.70) (innermost!) -> doesn't cross anything!
    #   16 (U1_TXC, x=23.0) goes DOWN to y=14.65 -> RIGHT past C12 to x=26.9 -> UP-RIGHT 45 deg to R21.1 (26.875, 12.10)!
    #   No, wait: R21 pad 1 at (26.875, 12.10) is ABOVE C12 (26.0, 13.70)! If U1_TXC passes right of C12 (x=27.25),
    #   it reaches R21.1 at (26.875, 12.10) with ZERO crossing of C12! Let's check C12 pad 2: (26.48, 13.70) right edge 26.76.
    #   x=27.15 clears C12 pad 2 by 0.30 mm!
    #   And R21.2 (28.525, 12.10) -> (32.00, 12.10) -> (32.30, 11.80) -> U2 pin 21 (33.25, 11.80)!
    tr(p3, F, [pad("U1", 17), (23.40, 14.10), (24.50, 14.10), (24.90, 13.70), pad("C12", 1)], 0.25)
    tr(N("U1_TXC"), F, [
        pad("U1", 16), (23.00, 14.65), (27.15, 14.65), (27.35, 14.45), (27.35, 12.95), (26.875, 12.50),
    ], RG_W)
    tr(N("RGMII_TXC"), F, [
        pad("R21", 2), (29.225, 11.80), pad("U2", 21),
    ], RG_W)

    # RXD3 & RXD2: clean non-crossing bends around U1.16 & C19 (x=21.60, pads x=[21.29, 21.91])
    tr(N("RGMII_RXD3"), F, [
        pad("U1", 15), (22.60, 14.80), (23.10, 15.30), (31.30, 15.30),
        (32.35, 14.25), (32.35, 12.60), pad("U2", 23),
    ], RG_W)
    tr(N("RGMII_RXD2"), F, [
        pad("U1", 14), (22.20, 15.25), (22.75, 15.80), (31.50, 15.80),
        (32.75, 14.55), (32.75, 13.00), pad("U2", 24),
    ], RG_W)
    # RXD1, RXD0, RXCTL: staggered 45-deg chamfers (>= 0.28 mm diagonal gap, >= 0.30 mm off RX_CLK!)
    tr(N("RGMII_RXD1"), F, [
        pad("U1", 11), (21.00, 16.75), (21.45, 17.20), (32.75, 17.20),
        (33.40, 16.55), (33.40, 14.80), (34.00, 14.20), pad("U2", 25),
    ], RG_W)
    tr(N("RGMII_RXD0"), F, [
        pad("U1", 10), (20.60, 17.20), (21.05, 17.65), (33.15, 17.65),
        (33.85, 16.95), (33.85, 15.00), (34.40, 14.45), pad("U2", 26),
    ], RG_W)
    tr(N("RGMII_RXCTL"), F, [
        pad("U1", 9), (20.20, 17.65), (20.65, 18.10), (33.55, 18.10),
        (34.30, 17.35), (34.30, 15.20), (34.80, 14.70), pad("U2", 27),
    ], RG_W)
    # RX_CLK: >= 0.40 mm clear of RXCTL, C30, and MCU_XO everywhere outside pads!
    tr(N("U2_RXC"), F, [
        pad("U2", 28), (35.20, 18.825), (34.425, 19.60), pad("R22", 1),
    ], RG_W)
    tr(N("RGMII_RXC"), F, [
        pad("R22", 2), (20.30, 19.60), (19.65, 18.95), (19.65, 14.45), (19.80, 14.30), pad("U1", 8),
    ], RG_W)

    # =========================================================================
    # 2. SGMII Differential Pairs (U2 -> J1, over SERIAL_ISLAND In2 GND)
    # =========================================================================
    # SGMII vias at x=49.05 (0.20 mm solder-mask dam & 0.30 mm drill clearance to J1 pad edge 49.50!)
    # Rear GND vias at x=49.12 (0.13 mm dam to 49.50 AND > 0.30 mm CHASSIS clearance to SH tail at 48.40, 9.00!)
    JV = 49.05
    JV_GND = 49.12
    # RD_N climbs on LEFT (x=40.20) to y=6.40; RD_P steps down early to y=12.90, climbs on RIGHT (x=41.20)
    tr(N("SFP_RD_N"), F, [pad("U2", 39), (40.20, 12.20)], SGMII_W)
    via(N("SFP_RD_N"), (40.20, 12.20), *VIA_S)
    tr(N("SFP_RD_N"), B, [(40.20, 12.20), (40.20, 6.40), (JV, 6.40)], SGMII_W)
    via(N("SFP_RD_N"), (JV, 6.40), *VIA_S)
    tr(N("SFP_RD_N"), F, [(JV, 6.40), pad("J1", 12)], SGMII_W)

    tr(N("SFP_RD_P"), F, [pad("U2", 38), (39.75, 12.60), (40.05, 12.90), (41.20, 12.90)], SGMII_W)
    via(N("SFP_RD_P"), (41.20, 12.90), *VIA_S)
    tr(N("SFP_RD_P"), B, [(41.20, 12.90), (41.20, 7.20), (JV, 7.20)], SGMII_W)
    via(N("SFP_RD_P"), (JV, 7.20), *VIA_S)
    tr(N("SFP_RD_P"), F, [(JV, 7.20), pad("J1", 13)], SGMII_W)

    # SFP_TD_N (y=11.40 -> 10.90) & SFP_TD_P (y=11.80 -> 11.55): clean gap >= 0.25 mm; clean P/N swap at wall
    tr(N("SFP_TD_P"), F, [pad("U2", 40), (39.85, 11.80), (40.10, 11.55), (45.80, 11.55)], SGMII_W)
    via(N("SFP_TD_P"), (45.80, 11.55), *VIA_S)
    tr(N("SFP_TD_P"), B, [(45.80, 11.55), (46.15, 11.20), (JV, 11.20)], SGMII_W)
    via(N("SFP_TD_P"), (JV, 11.20), *VIA_S)
    tr(N("SFP_TD_P"), F, [(JV, 11.20), pad("J1", 18)], SGMII_W)

    tr(N("SFP_TD_N"), F, [pad("U2", 41), (39.55, 11.40), (40.05, 10.90), (46.25, 10.90), (46.85, 11.50), (46.85, 12.00)], SGMII_W)
    via(N("SFP_TD_N"), (46.85, 12.00), *VIA_S)
    tr(N("SFP_TD_N"), B, [(46.85, 12.00), (JV, 12.00)], SGMII_W)
    via(N("SFP_TD_N"), (JV, 12.00), *VIA_S)
    tr(N("SFP_TD_N"), F, [(JV, 12.00), pad("J1", 19)], SGMII_W)

    # Rear-row J1 GND pins (11, 14, 17, 20) + return-current GND stitching vias (>= 0.65 mm from SGMII)
    for pin, y, vx in ((11, 5.60, 49.17), (14, 8.00, 49.12), (17, 10.40, 49.12), (20, 12.80, 49.12)):
        via(gnd, (vx, y), *VIA_S)
        tr(gnd, F, [(vx, y), pad("J1", pin)], 0.30)
    for gx, gy in ((40.15, 13.60), (42.05, 13.60), (45.20, 10.22), (46.85, 12.90)):
        via(gnd, (gx, gy), *VIA_S)

    # =========================================================================
    # 3. USB 2.0 Differential Pair (J4 -> U6 -> U1 pins 61/62)
    # =========================================================================
    tr(N("USB_DM"), F, [pad("J4", "B7"), (8.70, 9.85), (9.65, 8.90), (12.20, 8.90), (12.94, 9.65), pad("U6", 3)], 0.18)
    tr(N("USB_DM"), F, [pad("J4", "A7"), (8.72, 10.85)], 0.15)
    via(N("USB_DM"), (8.72, 10.85), *VIA_S)
    tr(N("USB_DM"), B, [(8.72, 10.85), (9.15, 10.42), (9.15, 9.40)], 0.15)
    via(N("USB_DM"), (9.15, 9.40), *VIA_S)
    tr(N("USB_DM"), F, [(9.15, 9.40), (9.65, 8.90)], 0.18)
    tr(N("USB_DM"), F, [pad("U6", 3), (14.55, 9.65), (15.10, 10.20), pad("U1", 61)], 0.18)

    tr(N("USB_DP"), F, [pad("J4", "A6"), (9.15, 10.35), (9.28, 10.48), (9.28, 11.35), pad("J4", "B6")], 0.18)
    tr(N("USB_DP"), F, [(9.28, 11.35), (9.28, 11.80), (9.95, 12.45), (12.10, 12.45), (12.94, 11.55), pad("U6", 1)], 0.18)
    tr(N("USB_DP"), F, [pad("U6", 1), (14.55, 11.55), (15.50, 10.60), pad("U1", 62)], 0.18)

    # =========================================================================
    # 4. Crystals (Y1 at U1, Y2 at U2) + PHY_RBIAS (R3)
    # =========================================================================
    # U1 Y1 (16.60, 18.20, 270): pin 1 MCU_XI=(15.75, 17.10), pin 3 MCU_XO=(17.45, 19.30)
    # Keep MCU_XI (x=18.30) & MCU_XO (x=18.95) >= 0.45 mm apart and well clear of RGMII_RXC (x=19.65)!
    tr(N("MCU_XI"), F, [pad("U1", 5), (18.60, 14.30), (18.25, 14.65), (18.25, 15.20), (17.75, 15.70), (16.30, 15.70), (15.75, 16.25), pad("Y1", 1)], 0.18)
    tr(N("MCU_XI"), F, [pad("Y1", 1), pad("C22", 1)], 0.18)
    tr(N("MCU_XO"), F, [pad("U1", 6), (19.00, 17.75), (17.45, 19.30), pad("Y1", 3)], 0.18)
    tr(N("MCU_XO"), F, [pad("Y1", 3), (17.45, 20.93), (17.08, 21.30), pad("C23", 1)], 0.18)

    # U2 Y2 (44.30, 7.60, 0): pin 1 XTAL2=(43.20, 8.45), pin 3 XTAL1=(45.40, 6.75)
    tr(N("PHY_XTAL2"), F, [pad("U2", 46), (42.25, 9.40), (43.20, 8.45), pad("Y2", 1)], 0.18)
    tr(N("PHY_XTAL2"), F, [pad("Y2", 1), (42.35, 8.45), (42.25, 8.35), (42.25, 5.05), (42.82, 4.50), pad("C25", 1)], 0.18)
    tr(N("PHY_XTAL1"), F, [pad("U2", 45), (44.30, 9.80), (44.70, 9.40), (46.50, 9.40), (46.80, 9.10), (46.80, 7.20), (46.35, 6.75), pad("Y2", 3)], 0.18)
    tr(N("PHY_XTAL1"), F, [pad("Y2", 3), (45.40, 4.78), (45.12, 4.50), pad("C24", 1)], 0.18)

    # PHY_RBIAS: U2 pin 48 (39.15, 8.60) -> R3.1 (39.95, 5.925)
    tr(N("PHY_RBIAS"), F, [pad("U2", 48), (39.65, 8.60), (39.95, 8.30), pad("R3", 1)], 0.20)

    # =========================================================================
    # 5. Power Corner (VBUS, FZ_5V, +5V, BUCK_SW, +3V3 bulk, BUCK_FB)
    # =========================================================================
    # VBUS B.Cu runs at y=16.35 (clears J4 bottom SH leg at y=15.97 AND +5V via at y=17.20!)
    tr(N("VBUS"), F, [pad("J4", "A4"), (8.90, 8.15)], 0.40)
    via(N("VBUS"), (8.90, 8.15), *VIA_S)
    tr(N("VBUS"), F, [pad("U6", 5), (9.80, 10.60)], 0.30)
    via(N("VBUS"), (9.80, 10.60), *VIA_S)
    tr(N("VBUS"), F, [pad("J4", "A9"), (9.10, 13.05)], 0.45)
    via(N("VBUS"), (9.10, 13.05), *VIA_S)
    tr(N("VBUS"), B, [(8.90, 8.15), (9.80, 9.05), (9.80, 10.60), (9.80, 12.35), (9.10, 13.05),
                      (9.10, 16.35), (4.55, 16.35), (3.80, 16.35)], 0.45)
    # VBUS branch to R26.1 (VBUS_DET voltage divider)
    tr(N("VBUS"), B, [(8.90, 8.15), (10.75, 6.30), (12.70, 6.30)], 0.25)
    via(N("VBUS"), (12.70, 6.30), *VIA_S)
    tr(N("VBUS"), F, [(12.70, 6.30), pad("R26", 1)], 0.25)
    via(N("VBUS"), (3.80, 16.35), *VIA_S)
    via(N("VBUS"), (4.55, 16.35), *VIA_S)
    tr(N("VBUS"), F, [(3.80, 16.35), (3.80, 17.425), pad("C44", 1)], 0.50)
    tr(N("VBUS"), F, [(4.55, 16.35), (4.55, 17.425), (3.80, 17.425)], 0.40)
    tr(N("VBUS"), F, [(4.55, 17.425), (4.55, 18.45), pad("U5", 3)], 0.40)

    # FZ_5V: 0.25 mm stub out of U5.6 -> C1.1 -> 2 parallel vias (8.40 & 9.10, 19.55) -> fat 0.50 mm B.Cu to J2.1!
    tr(N("FZ_5V"), F, [pad("U5", 6), (8.40, 18.45)], 0.25)
    tr(N("FZ_5V"), F, [(8.40, 18.45), (8.75, 18.68), pad("C1", 1)], 0.40)
    tr(N("FZ_5V"), F, [pad("C1", 1), (9.10, 19.55), (8.40, 19.55)], 0.40)
    via(N("FZ_5V"), (8.40, 19.55), *VIA_S)
    via(N("FZ_5V"), (9.10, 19.55), *VIA_S)
    tr(N("FZ_5V"), B, [(9.10, 19.55), (8.40, 19.55), (7.65, 20.30), (7.65, 25.23), (8.58, 26.16), pad("J2", 1)], 0.50)

    # +5V: 2 parallel vias at U5 output (6.80, 17.20 & 6.80, 17.95 between U5.2/7) + 2 at U3 input!
    p5 = N("+5V")
    tr(p5, F, [pad("U5", 2), (6.80, 17.95), pad("U5", 7)], 0.30)
    tr(p5, F, [(6.80, 17.95), (6.80, 17.20)], 0.30)
    via(p5, (6.80, 17.20), *VIA_S)
    via(p5, (6.80, 17.95), *VIA_S)
    tr(p5, B, [(6.80, 17.95), (6.80, 17.20), (8.10, 17.20), (9.95, 19.05), (9.95, 19.95), (10.70, 19.80),
               pad("TP1", 1), (11.35, 20.05), (11.35, 22.10), (11.35, 23.10)], 0.60)
    via(p5, (11.35, 22.10), *VIA_S)
    via(p5, (11.35, 23.10), *VIA_S)
    tr(p5, F, [(11.35, 22.10), (12.10, 21.825), pad("C2", 1)], 0.50)
    tr(p5, F, [(11.35, 23.10), (10.50, 23.35), pad("U3", 4)], 0.50)
    # Tie U3.1 (EN) to +5V cleanly via B.Cu above U3 center (exact vertex at (9.95, 19.95)!)
    tr(p5, F, [pad("U3", 1), (8.95, 21.45), (8.95, 20.55)], 0.25)
    via(p5, (8.95, 20.55), *VIA_S)
    tr(p5, B, [(8.95, 20.55), (9.95, 19.95)], 0.35)
    # U5 GND pins 4-5 & pin 1 (via left of pin 1 at (5.30, 17.45), clear of VBUS at x=4.55 & U5 mark!)
    tr(gnd, F, [pad("U5", 4), pad("U5", 5)], 0.30)
    tr(gnd, F, [pad("U5", 1), (5.30, 17.45)], 0.25)
    via(gnd, (5.30, 17.45), *VIA_S)
    # Explicit U3 GND pin 2 via under U3 body (clear of paste & +5V EN bridge!)
    tr(gnd, F, [pad("U3", 2), (8.95, 22.40)], 0.30)
    via(gnd, (8.95, 22.40), *VIA_S)

    # Buck switching loop: U3.3 -> L3.1 (short, wide)
    tr(N("BUCK_SW"), F, [pad("U3", 3), (6.025, 23.30), pad("L3", 1)], 0.60)
    # L3.2 (+3V3) -> C3.1 (+3V3) fat direct F.Cu pour/trace + 3 parallel +3V3 vias + 3 parallel GND vias
    tr(p3, F, [pad("L3", 2), (3.875, 22.35), (3.45, 22.35), pad("C3", 1)], 1.00)
    for vx, vy in ((3.05, 21.55), (3.85, 21.55), (3.05, 22.35)):
        tr(p3, F, [(vx, vy), (3.45, 22.35)], 0.50)
        via(p3, (vx, vy), *VIA)
    for gx, gy in ((1.55, 25.35), (2.35, 25.35), (3.15, 25.35)):
        tr(gnd, F, [pad("C3", 2), (1.85, 25.35), (gx, gy)], 0.50)
        via(gnd, (gx, gy), *VIA)
    # Buck feedback (exact shared vertex at (12.60, 20.61)!)
    tr(N("BUCK_FB"), F, [pad("U3", 5), (11.50, 21.45), (12.00, 20.61), pad("R1", 2)], 0.20)
    tr(N("BUCK_FB"), F, [pad("R1", 2), (12.60, 20.61), pad("R2", 1)], 0.20)
    tr(N("BUCK_FB"), F, [(12.60, 20.61), (12.60, 18.00), (12.775, 17.80), pad("C4", 2)], 0.20)
    tr(p3, F, [pad("R1", 1), (11.225, 19.00), pad("C4", 1)], 0.25)

    # =========================================================================
    # 6. U1 Exposed Pad Thermal Vias (between paste squares!) + VDDA + Supply Straps
    # =========================================================================
    for dx in (-1.30, 0.0, 1.30):
        for dy in (-1.30, 0.0, 1.30):
            via(gnd, (U1X + dx, U1Y + dy), *VIA_S)
    # VSSA (pin 12 straight up at x=21.40!), VSS (pin 18), VSS (pin 49) strapped inward to exposed pad
    tr(gnd, F, [pad("U1", 12), (21.40, 12.20)], 0.18)
    tr(gnd, F, [pad("U1", 18), (U1X + 2.50, U1Y + 3.20), (U1X + 2.20, U1Y + 2.50)], 0.20)
    tr(gnd, F, [pad("U1", 49), (U1X - 2.40, U1Y - 2.50)], 0.20)
    # U1 supply pin groups -> local 0402 caps (U1.31 jogs up to C13 at y=7.45, clearing SFP_SDA via at y=8.20!)
    tr(p3, F, [pad("U1", 67), (15.50, 12.60), pad("C15", 1)], 0.25)
    tr(p3, F, [pad("U1", 68), (15.50, 13.00), (15.50, 12.60)], 0.25)
    tr(p3, F, [pad("U1", 1), (16.50, 13.738), (15.50, 13.00)], 0.25)
    tr(p3, F, [pad("U1", 50), (17.40, 5.30), (15.40, 5.30), (14.98, 5.70), pad("C14", 1)], 0.25)
    tr(p3, F, [pad("U1", 51), (17.00, 5.30), (17.40, 5.30)], 0.25)
    tr(p3, F, [pad("U1", 31), (24.65, 7.80), (25.00, 7.45), pad("C13", 1)], 0.20)
    tr(p3, F, [pad("U1", 32), pad("C13", 1)], 0.20)

    # VDDA: U1 pin 13 -> C19.1 (21.60, 14.97) + inward via at (21.95, 12.90) -> VDDA_ISLAND -> FB1/C18
    vdda = N("VDDA")
    tr(vdda, F, [pad("U1", 13), (21.80, 13.20), (21.95, 13.05), (21.95, 12.90)], 0.18)
    via(vdda, (21.95, 12.90), *VIA_S)
    tr(vdda, F, [pad("U1", 13), (21.80, 14.35), (21.60, 14.55), pad("C19", 1)], 0.18)
    tr(gnd, F, [pad("C19", 2), (21.60, 16.50)], 0.20)
    via(gnd, (21.60, 16.50), *VIA_S)
    tr(vdda, F, [pad("FB1", 2), (29.80, 21.40), (30.60, 21.22), pad("C18", 1)], 0.30)
    via(vdda, (29.80, 21.40), *VIA_S)
    tr(p3, F, [pad("FB1", 1), (26.55, 21.40)], 0.30)
    via(p3, (26.55, 21.40), *VIA_S)

    # =========================================================================
    # 7. U2 1.1 V Switcher (LX -> L4 -> C41 -> V11_ISLAND) & All PHY_1V1 Pins
    # =========================================================================
    v11 = N("PHY_1V1")
    # U2 pins 29-31 (+3V3, incl. VDD33_LX switcher input) -> wide 0.40 mm spine to C30 & C40 + local +3V3 via!
    tr(p3, F, [pad("U2", 29), pad("U2", 31)], 0.20)
    tr(p3, F, [pad("U2", 30), (36.00, 14.65)], 0.25)
    tr(p3, F, [(36.00, 14.65), (36.50, 15.17), pad("C30", 1)], 0.40)
    tr(p3, F, [(36.00, 14.65), (35.82, 14.85), (35.82, 17.12), (36.10, 17.40), (36.425, 17.725), pad("C40", 1)], 0.40)
    via(p3, (36.10, 17.40), *VIA_S)
    # LX (pin 32): 0.20 mm stub out of pin 32, then 0.40 mm right into L4.1 (38.325, 16.00, clear of C30!)
    tr(N("PHY_LX"), F, [pad("U2", 32), (36.80, 14.35)], 0.20)
    tr(N("PHY_LX"), F, [(36.80, 14.35), (37.55, 15.10), (37.55, 15.70), (37.85, 16.00), pad("L4", 1)], 0.40)
    # L4.2 -> C41.1 + 3 parallel PHY_1V1 vias into V11_ISLAND
    tr(v11, F, [pad("L4", 2), pad("C41", 1)], 0.60)
    for vx, vy in ((41.55, 15.55), (41.55, 16.45), (42.30, 16.00)):
        tr(v11, F, [(vx, vy), (41.55, 16.00)], 0.40)
        via(v11, (vx, vy), *VIA_S)
    # U2 PHY_1V1 pins -> local 0402 caps -> vias into V11_ISLAND
    tr(v11, F, [pad("U2", 9), pad("C32", 1)], 0.25)
    via(v11, (35.20, 6.95), *VIA_S)
    tr(v11, F, [pad("U2", 4), pad("C31", 1)], 0.25)
    via(v11, (37.20, 6.95), *VIA_S)
    # U2 pin 47 (AVDDL) -> C33.1 -> 2 parallel vias right into V11_ISLAND top-right arm + top F.Cu tie!
    tr(v11, F, [pad("U2", 47), (40.80, 9.00)], 0.22)
    tr(v11, F, [(40.80, 9.00), (41.30, 8.50), pad("C33", 1)], 0.30)
    tr(v11, F, [pad("C33", 1), (41.885, 5.68), (41.885, 3.25)], 0.22)
    tr(v11, F, [(41.885, 3.25), (41.15, 3.25)], 0.30)
    via(v11, (41.885, 3.25), *VIA_S)
    via(v11, (41.15, 3.25), *VIA_S)
    tr(v11, F, [(41.15, 3.25), (36.50, 3.25), (36.20, 3.55), (36.20, 6.95)], 0.22)
    via(v11, (36.20, 6.95), *VIA_S)
    tr(v11, F, [(35.20, 6.95), (36.20, 6.95), (37.20, 6.95)], 0.25)
    # U2 pin 22 -> C34.1 -> via into V11_ISLAND
    tr(v11, F, [pad("U2", 22), (31.68, 12.20), pad("C34", 1)], 0.25)
    via(v11, (31.68, 12.75), *VIA_S)
    # TP5 (bottom side, 40.20, 18.60) -> via straight into V11_ISLAND
    tr(v11, B, [pad("TP5", 1), (40.20, 18.60)], 0.25)
    via(v11, (40.20, 18.60), *VIA_S)
    # U2 top +3V3 pins 12 & 1 -> C27 & C26 (rot=270: pad 1 top at 4.82 -> via at y=4.05 clears U2 mark!)
    tr(p3, F, [pad("U2", 12), pad("C27", 1)], 0.25)
    tr(p3, F, [pad("C27", 1), (32.60, 6.20)], 0.25)
    via(p3, (32.60, 6.20), *VIA_S)
    tr(p3, F, [pad("U2", 1), (38.40, 7.05), (39.12, 6.33), (39.12, 5.25), (38.99, 5.12), pad("C26", 1)], 0.20)
    tr(p3, F, [pad("C26", 1), (38.50, 4.35)], 0.22)
    via(p3, (38.50, 4.35), *VIA_S)
    # U2 RESERVED_G pin 43 -> exposed pad
    tr(gnd, F, [pad("U2", 43), (U2X + 2.00, U2Y - 0.20)], 0.20)

    # =========================================================================
    # 8. Module Power Switch U4, Filters L1/L2, and SFP VccR/VccT into Cage
    # =========================================================================
    # SFP_3V3: 100% hand-routed bar (exact vertices!) -> U4.6, L1, L2, C9, C7, TP3, R10/R7/R6/R5/R9
    sfp3 = N("SFP_3V3")
    tr(sfp3, F, [pad("U4", 6), (62.64, 17.95), (63.85, 17.95), (66.85, 17.95), (66.85, 22.20), pad("C7", 1)], 0.60)
    tr(sfp3, F, [(63.85, 17.95), (63.85, 18.20), (63.85, 19.20), pad("C9", 1)], 0.45)
    via(sfp3, (63.85, 18.20), *VIA_S)
    tr(sfp3, B, [(63.85, 18.20), pad("TP3", 1)], 0.30)
    tr(sfp3, F, [(66.85, 17.95), (70.00, 17.95), (71.40, 17.95), (72.80, 17.95), (74.20, 17.95), (77.40, 17.95)], 0.30)
    for rref, rx in (("R10", 70.00), ("R7", 71.40), ("R6", 72.80), ("R5", 74.20), ("R9", 77.40)):
        tr(sfp3, F, [(rx, 17.95), pad(rref, 1)], 0.25)
    tr(p3, F, [pad("R8", 1), (76.50, 18.79)], 0.22)
    via(p3, (76.50, 18.79), *VIA_S)
    # U4.1 (+3V3 input): 2 parallel vias right beside pin 1 (plus C5.1's via = 3 total on ~1 A input!)
    tr(p3, F, [pad("U4", 1), (60.93, 19.08), (61.65, 19.08)], 0.35)
    via(p3, (60.93, 19.08), *VIA_S)
    via(p3, (61.65, 19.08), *VIA_S)
    # U4 local resistor hops on F.Cu
    tr(N("SFP_PWR_EN"), F, [pad("U4", 3), (59.65, 21.55), (58.71, 20.60), pad("R15", 1)], 0.18)
    tr(N("U4_ILIM"), F, [pad("U4", 5), pad("R19", 1)], 0.18)
    tr(N("SFP_FAULT"), F, [pad("U4", 4), (63.94, 21.55), (64.29, 21.90), pad("R20", 2)], 0.18)
    tr(sfp3, F, [(62.64, 17.95), (55.875, 17.95), pad("L1", 1)], 0.60)
    tr(sfp3, F, [(55.875, 17.95), (48.425, 17.95), pad("L2", 1)], 0.60)
    # L2.2 -> C11.1 + C8.1 + 2 parallel SFP_VCCR vias -> B.Cu (x=50.60) -> J1.15
    vccr = N("SFP_VCCR")
    tr(vccr, F, [pad("L2", 2), (50.575, 20.95), (49.425, 22.00), pad("C8", 1)], 0.50)
    tr(vccr, F, [(49.425, 22.00), pad("C11", 1)], 0.35)
    tr(vccr, F, [pad("L2", 2), (51.40, 19.35), (51.40, 20.10)], 0.50)
    via(vccr, (51.40, 19.35), *VIA_S)
    via(vccr, (51.40, 20.10), *VIA_S)
    tr(vccr, B, [(51.40, 20.10), (51.40, 19.35), (50.60, 18.55), (50.60, 9.60), (51.40, 8.80), (51.80, 8.80), (52.50, 8.80)], 0.50)
    via(vccr, (52.50, 8.80), *VIA_S)
    via(vccr, (51.80, 8.80), *VIA_S)
    tr(vccr, F, [(51.80, 8.80), (52.50, 8.80), pad("J1", 15)], 0.50)

    # L1.2 -> C10.1 (rot=180 -> pad 1 right at 53.88!) + C38.1 + 2 parallel SFP_VCCT vias -> B.Cu -> J1.16
    vcct = N("SFP_VCCT")
    tr(vcct, F, [pad("L1", 2), (53.725, 20.95), (53.88, 21.10), pad("C10", 1)], 0.50)
    tr(vcct, F, [(53.725, 20.95), (55.625, 22.00), pad("C38", 1)], 0.50)
    tr(vcct, F, [pad("L1", 2), (52.55, 19.35), (52.55, 20.10)], 0.50)
    via(vcct, (52.55, 19.35), *VIA_S)
    via(vcct, (52.55, 20.10), *VIA_S)
    tr(vcct, B, [(52.55, 20.10), (52.55, 19.35), (51.55, 18.35), (51.55, 9.85), (51.80, 9.60), (52.50, 9.60)], 0.50)
    via(vcct, (52.50, 9.60), *VIA_S)
    via(vcct, (51.80, 9.60), *VIA_S)
    tr(vcct, F, [(51.80, 9.60), (52.50, 9.60), pad("J1", 16)], 0.50)

    # =========================================================================
    # 9. Clean Escapes for Dense 0.4 mm-pitch U1 Pins & J1 Front-Row Pins
    # =========================================================================
    # Even U1.36..44 go outward (RS1/RS0/TX_DIS enter J1 from left!), odd 37..45 go inward (TX_FAULT/MOD_ABS/RX_LOS right!)
    # Corner pin 35 (PHY_MDC) goes up-right outward; pin 44 (MCU_TX) stays on F.Cu straight up!
    px, py = pad("U1", 35)
    tr(N("PHY_MDC"), F, [(px, py), (px, py - 0.60), (px + 0.35, py - 0.95)], 0.15)
    via(N("PHY_MDC"), (px + 0.35, py - 0.95), *VIA_S)
    for k in range(36, 46):
        px, py = pad("U1", k)
        vy = py - 0.95 if (k % 2 == 0) else py + 0.85
        net = [p for p in fps["U1"].Pads() if p.GetNumber() == str(k)][0].GetNet()
        tr(net, F, [(px, py), (px, vy)], 0.15)
        via(net, (px, vy), *VIA_S)
    for k, dx in ((20, -0.85), (22, -0.85), (29, -0.85)):
        px, py = pad("U1", k)
        net = [p for p in fps["U1"].Pads() if p.GetNumber() == str(k)][0].GetNet()
        tr(net, F, [(px, py), (px + dx, py)], 0.15)
        via(net, (px + dx, py), *VIA_S)
    # U1 debug & fault pins: 48=SWDIO outward, 52=SWCLK outward, 53=SFP_FAULT inward (staggered!)
    px, py = pad("U1", 48)
    tr(N("SWDIO"), F, [(px, py), (px, py - 0.95)], 0.15)
    via(N("SWDIO"), (px, py - 0.95), *VIA_S)
    for k, dx in ((52, -0.95), (53, +0.85)):
        px, py = pad("U1", k)
        net = [p for p in fps["U1"].Pads() if p.GetNumber() == str(k)][0].GetNet()
        tr(net, F, [(px, py), (px + dx, py)], 0.15)
        via(net, (px + dx, py), *VIA_S)
    # SFP_SDA (pin 30, y=8.20): step slightly down to (25.05, 8.43) to clear C13 & SFP_RX_LOS (y=7.91)
    px, py = pad("U1", 30)
    tr(N("SFP_SDA"), F, [(px, py), (24.82, 8.20), (25.05, 8.43)], 0.15)
    via(N("SFP_SDA"), (25.05, 8.43), *VIA_S)
    px, py = pad("U1", 7)
    tr(N("NRST"), F, [(px, py), (px, py - 0.85)], 0.15)
    via(N("NRST"), (px, py - 0.85), *VIA_S)
    px, py = pad("U1", 63)
    tr(N("BOOT0"), F, [(px, py), (px + 0.85, py)], 0.15)
    via(N("BOOT0"), (px + 0.85, py), *VIA_S)
    # Explicit clean ties for C5.2, C8.2/C10.2, C17.2, C29.1, C48.2 (clear of B.Cu highways!)
    tr(gnd, F, [pad("C5", 2), (59.40, 19.20), (59.40, 20.00), (60.00, 20.60), pad("U4", 2)], 0.25)
    tr(gnd, F, [pad("C8", 2), (51.95, 22.00), pad("C10", 2)], 0.30)
    tr(gnd, F, [(51.95, 22.00), (51.95, 20.85)], 0.30)
    via(gnd, (51.95, 20.85), *VIA_S)
    tr(gnd, F, [pad("C17", 2), (29.90, 23.20), (30.60, 22.50), pad("C18", 2)], 0.25)
    tr(p3, F, [pad("C29", 1), (39.30, 21.68), (39.30, 21.35)], 0.25)
    via(p3, (39.30, 21.35), *VIA_S)
    tr(gnd, F, [pad("C26", 2), (37.85, 6.08), (37.85, 5.22), pad("C31", 2)], 0.18)
    tr(gnd, F, [pad("C48", 2), (24.55, 4.05), (24.55, 1.85), (24.30, 1.60), pad("D5", 2)], 0.25)
    # J1 front row GND pins (1, 10) in line with escape vias (x=61.20)
    for pin, y in ((10, 5.20), (1, 12.40)):
        via(gnd, (61.20, y), *VIA_S)
        tr(gnd, F, [(61.20, y), pad("J1", pin)], 0.30)
    j1_vias = {}
    for pin in range(2, 10):
        px, py = pad("J1", pin)
        vx = 61.20 if (pin % 2 == 0) else 62.05
        net = [p for p in fps["J1"].Pads() if p.GetNumber() == str(pin)][0].GetNet()
        tr(net, F, [(px, py), (vx, py)], 0.15)
        via(net, (vx, py), *VIA_S)
        j1_vias[pin] = (vx, py)

    # =========================================================================
    # 10. Crossing-Free SFP Bus: Left Door 1 (RS1/RS0/TX_DIS) + Right Door 2/3 (R10..R9 <-> J1)
    # =========================================================================
    # Outward U1 vias (42=RS1, 40=RS0, 38=TX_DIS) -> Door 1 (x=59.15..59.85) -> J1.9/7/3 from LEFT!
    for u1p, j1p, name, ytop, xv, yh, xup in (
        (42, 9, "SFP_RS1",        3.70, 28.90, 22.05, 59.15),
        (40, 7, "SFP_RS0",        4.05, 28.55, 22.40, 59.50),
        (38, 3, "SFP_TX_DISABLE", 4.40, 28.20, 22.75, 59.85),
    ):
        ux, uy = pad("U1", u1p)
        jx, jy = j1_vias[j1p]
        tr(N(name), B, [
            (ux, uy - 0.95), (ux, ytop), (xv - 0.35, ytop), (xv, ytop + 0.35),
            (xv, yh - 0.35), (xv + 0.35, yh), (xup - 0.35, yh), (xup, yh - 0.35),
            (xup, jy + 0.35), (xup + 0.35, jy), (jx, jy),
        ], 0.15)

    # Pull-up resistor drop vias right below R10, R7, R6, R5, R8, R9 (y=20.65)
    r_vias = {}
    for rref, name, rx in (
        ("R10", "SFP_TX_FAULT",   70.00),
        ("R7",  "SFP_TX_DISABLE", 71.40),
        ("R6",  "SFP_SDA",        72.80),
        ("R5",  "SFP_SCL",        74.20),
        ("R8",  "SFP_MOD_ABS",    75.60),
        ("R9",  "SFP_RX_LOS",     77.40),
    ):
        tr(N(name), F, [pad(rref, 2), (rx, 20.65)], 0.15)
        via(N(name), (rx, 20.65), *VIA_S)
        r_vias[name] = (rx, 20.65)

    # Inward U1 vias (37=TX_FAULT, 39=MOD_ABS, 41=RX_LOS) -> continue right under U4/C7 -> R10/R8/R9 vias!
    for u1p, name, ymid, xv, yh, xstep, y2 in (
        (37, "SFP_TX_FAULT", 7.25, 27.85, 23.10, 60.20, 21.80),
        (39, "SFP_MOD_ABS",  7.58, 27.50, 23.45, 60.55, 22.15),
        (41, "SFP_RX_LOS",   7.91, 27.15, 23.80, 60.90, 22.50),
    ):
        ux, uy = pad("U1", u1p)
        rx, ry = r_vias[name]
        tr(N(name), B, [
            (ux, uy + 0.85), (ux, ymid), (xv - 0.35, ymid), (xv, ymid + 0.35),
            (xv, yh - 0.35), (xv + 0.35, yh), (xstep, yh), (xstep + (yh - y2), y2),
            (rx - 0.35, y2), (rx, y2 - 0.35), (rx, ry),
        ], 0.15)

    # All 6 pull-up signals exit R10..R9 UP through Door 2/3 & Gap A/B into J1.2..J1.8 from the RIGHT!
    tr(N("SFP_TX_FAULT"), B, [
        r_vias["SFP_TX_FAULT"], (70.00, 13.15), (69.65, 12.80),
        (63.05, 12.80), (62.70, 12.45), (62.70, 11.95), (62.35, 11.60), j1_vias[2],
    ], 0.15)
    tr(N("SFP_TX_DISABLE"), B, [
        r_vias["SFP_TX_DISABLE"], (71.40, 12.80), (71.05, 12.45),
        (63.40, 12.45), (63.05, 12.10), (63.05, 11.15), (62.70, 10.80), j1_vias[3],
    ], 0.15)
    tr(N("SFP_SDA"), B, [
        r_vias["SFP_SDA"], (72.80, 17.80), (72.10, 17.10), (72.10, 12.45), (71.75, 12.10),
        (63.75, 12.10), (63.40, 11.75), (63.40, 10.35), (63.05, 10.00), j1_vias[4],
    ], 0.15)
    tr(N("SFP_SCL"), B, [
        r_vias["SFP_SCL"], (74.20, 18.60), (72.80, 17.20), (72.80, 9.20), (72.45, 8.85),
        (62.40, 8.85), j1_vias[5],
    ], 0.15)
    tr(N("SFP_MOD_ABS"), B, [
        r_vias["SFP_MOD_ABS"], (75.60, 19.30), (73.50, 17.20), (73.50, 8.75), (73.15, 8.40),
        j1_vias[6],
    ], 0.15)
    tr(N("SFP_RX_LOS"), B, [
        r_vias["SFP_RX_LOS"], (77.40, 7.15), (77.05, 6.80), j1_vias[8],
    ], 0.15)

    # =========================================================================
    # 11. Hand-Routed Long U1->Right-Side Control Nets (MCU_TX, MCU_RX, FZ_TX/RX, SFP_PWR_EN, SFP_FAULT)
    # =========================================================================
    # Direct F.Cu Flipper UART stubs (R18.1 -> J2.13, R17.2 -> J2.14, 0 vias!)
    tr(N("FZ_TX"), F, [pad("R18", 1), (53.79, 25.65), (54.30, 26.16), pad("J2", 13)], 0.18)
    tr(N("FZ_RX"), F, [pad("R17", 2), (57.35, 25.65), (56.84, 26.16), pad("J2", 14)], 0.18)

    # MCU_TX: U1.44 outward via (19.80, 4.91) -> B.Cu y=3.35 -> down x=30.40 -> y=20.75 -> F.Cu y=22.88 -> R17.1!
    ux, uy = pad("U1", 44)
    tr(N("MCU_TX"), B, [
        (ux, uy - 0.95), (ux, 3.70), (20.15, 3.35), (30.05, 3.35), (30.40, 3.70),
        (30.40, 20.40), (30.75, 20.75), (45.60, 20.75),
    ], 0.15)
    via(N("MCU_TX"), (45.60, 20.75), *VIA_S)
    tr(N("MCU_TX"), F, [
        (45.60, 20.75), (45.60, 22.53), (45.95, 22.88), (55.98, 22.88), (56.33, 23.23), pad("R17", 1),
    ], 0.15)

    # MCU_RX: U1.45 inward via (19.40, 6.71) -> B.Cu x=18.30 -> via (18.80, 23.75) -> F.Cu y=23.95 -> hop over R18.1 at y=23.22 -> R18.2!
    ux, uy = pad("U1", 45)
    tr(N("MCU_RX"), B, [
        (ux, uy + 0.85), (ux, 7.05), (18.30, 8.15), (18.30, 23.25), (18.80, 23.75),
    ], 0.15)
    via(N("MCU_RX"), (18.80, 23.75), *VIA_S)
    tr(N("MCU_RX"), F, [
        (18.80, 23.75), (19.00, 23.95), (52.50, 23.95), (53.23, 23.22),
        (54.46, 23.22), (54.81, 23.57), pad("R18", 2),
    ], 0.15)

    # SFP_PWR_EN: U1.43 inward via -> B.Cu x=19.55 -> jog around NRST via to x=20.85 ->
    # via (20.85, 24.45) -> F.Cu y=24.45 -> B.Cu jump under FZ_TX/FZ_RX (x=53.05..58.10) -> F.Cu -> R15.1!
    ux, uy = pad("U1", 43)
    tr(N("SFP_PWR_EN"), B, [
        (ux, uy + 0.85), (ux, 7.15), (19.55, 7.80), (19.55, 11.65), (19.90, 12.00),
        (20.50, 12.00), (20.85, 12.35), (20.85, 24.45),
    ], 0.15)
    via(N("SFP_PWR_EN"), (20.85, 24.45), *VIA_S)
    tr(N("SFP_PWR_EN"), F, [(20.85, 24.45), (53.05, 24.45)], 0.15)
    via(N("SFP_PWR_EN"), (53.05, 24.45), *VIA_S)
    tr(N("SFP_PWR_EN"), B, [(53.05, 24.45), (58.10, 24.45)], 0.15)
    via(N("SFP_PWR_EN"), (58.10, 24.45), *VIA_S)
    tr(N("SFP_PWR_EN"), F, [(58.10, 24.45), (58.36, 24.45), (58.71, 24.10), pad("R15", 1)], 0.15)

    # SFP_FAULT: U1.53 inward via (17.11, 7.00) -> B.Cu x=17.90 -> via (17.90, 24.30) ->
    # F.Cu y=25.00 -> B.Cu jump under FZ_TX/FZ_RX (staggered x=50.50..60.65 at y=25.00!) -> F.Cu -> R20.2!
    ux, uy = pad("U1", 53)
    tr(N("SFP_FAULT"), B, [
        (ux + 0.85, uy), (17.90, 7.79), (17.90, 24.30),
    ], 0.15)
    via(N("SFP_FAULT"), (17.90, 24.30), *VIA_S)
    tr(N("SFP_FAULT"), F, [(17.90, 24.30), (18.60, 25.00), (50.50, 25.00)], 0.15)
    via(N("SFP_FAULT"), (50.50, 25.00), *VIA_S)
    tr(N("SFP_FAULT"), B, [(50.50, 25.00), (60.65, 25.00)], 0.15)
    via(N("SFP_FAULT"), (60.65, 25.00), *VIA_S)
    tr(N("SFP_FAULT"), F, [(60.65, 25.00), (63.79, 25.00), (64.29, 24.50), pad("R20", 2)], 0.15)


# ---------------------------------------------------------------------------
# Plane Fan-out (every remaining SMD GND / +3V3 pad gets a clean via)
# ---------------------------------------------------------------------------
def _rect_dist(px, py, r):
    return math.hypot(max(r[0] - px, 0, px - r[2]), max(r[1] - py, 0, py - r[3]))


def _seg_dist(px, py, a, b):
    (ax, ay), (bx, by) = a, b
    vx, vy = bx - ax, by - ay
    L = vx * vx + vy * vy
    t = 0 if L == 0 else max(0, min(1, ((px - ax) * vx + (py - ay) * vy) / L))
    return math.hypot(px - ax - t * vx, py - ay - t * vy)


def fanout(board, fps, netinfo, mm):
    ox, oy = _mm(mm(0, 0).x), _mm(mm(0, 0).y)
    # Collect existing obstacles
    pads = []
    drills = []
    for fp in board.GetFootprints():
        ref = fp.GetReference()
        for p in fp.Pads():
            bb, c = p.GetBoundingBox(), p.GetPosition()
            r = (_mm(bb.GetX()) - ox, _mm(bb.GetY()) - oy, _mm(bb.GetRight()) - ox, _mm(bb.GetBottom()) - oy)
            pads.append((p.GetNetname(), r, p, ref))
            if p.GetAttribute() in (pcbnew.PAD_ATTRIB_PTH, pcbnew.PAD_ATTRIB_NPTH):
                ds = p.GetDrillSize()
                dx, dy = _mm(ds.x), _mm(ds.y)
                half = (max(dx, dy) - min(dx, dy)) / 2
                ang = math.radians(p.GetOrientationDegrees()) + (math.pi / 2 if dy > dx else 0)
                ux, uy = math.cos(ang) * half, -math.sin(ang) * half
                cx, cy = _mm(c.x) - ox, _mm(c.y) - oy
                drills.append(((cx - ux, cy - uy), (cx + ux, cy + uy), min(dx, dy) / 2))

    segs = []  # (net, layer, a, b, hw)
    vias = []  # (net, x, y, r)
    for t in board.GetTracks():
        a = (_mm(t.GetStart().x) - ox, _mm(t.GetStart().y) - oy)
        if t.GetClass() == "PCB_VIA":
            vias.append((t.GetNetname(), a[0], a[1], _mm(t.GetWidth(pcbnew.F_Cu)) / 2))
        else:
            b = (_mm(t.GetEnd().x) - ox, _mm(t.GetEnd().y) - oy)
            segs.append((t.GetNetname(), t.GetLayer(), a, b, _mm(t.GetWidth()) / 2))

    marks = [m[1:] for m in _L.silk_marks(board, ox, oy)]
    vr = VIA_S[0] / 2
    hr = VIA_S[1] / 2
    CLEAR = 0.20

    # Pads already connected to a via/plane by hand routing
    SKIP = {
        ("U1", "1"), ("U1", "12"), ("U1", "17"), ("U1", "18"), ("U1", "31"), ("U1", "32"),
        ("U1", "49"), ("U1", "50"), ("U1", "51"), ("U1", "67"), ("U1", "68"), ("U1", "69"),
        ("U2", "1"), ("U2", "12"), ("U2", "29"), ("U2", "30"), ("U2", "31"), ("U2", "43"), ("U2", "49"),
        ("C3", "1"), ("C3", "2"), ("L3", "2"), ("C19", "2"),
        ("C26", "1"), ("C27", "1"), ("C30", "1"), ("FB1", "1"), ("U5", "1"), ("U3", "2"), ("J4", "B1"),
        ("C5", "2"), ("C10", "2"), ("C8", "2"), ("R8", "1"), ("C17", "2"), ("C29", "1"), ("C48", "2"), ("C26", "2"), ("U4", "1"),
    }

    def free_point(net, layer, x, y, r, is_via):
        e = 0.85 + r
        if not (e < x < W - e and e < y < H - STEP - e):
            return False
        cx0, cy0, cx1, cy1 = CAGE
        # Keep non-J3/TP vias 0.80 mm clear of CAGE exterior; allow inside CAGE only on B.Cu (e.g. J3)
        inside_cage = (cx0 < x < cx1 and cy0 < y < cy1)
        if not inside_cage:
            if cx0 - r - 0.80 < x < cx1 + r + 0.80 and cy0 - r - 0.80 < y < cy1 + r + 0.80:
                return False
        elif layer == F:
            return False
        for hx, hy in HOLES:
            if math.hypot(x - hx, y - hy) < 2.5 + r:
                return False
        if is_via:
            for a_, b_, dr in drills:
                if _seg_dist(x, y, a_, b_) < dr + hr + 0.27:
                    return False
            if any(_rect_dist(x, y, m) < r + MARK_CLEAR + 0.05 for m in marks):
                return False
            # Never place a via drill under any top-side paste aperture (or any SMD pad)
            for _, rect, p_, _ in pads:
                if p_.GetAttribute() == pcbnew.PAD_ATTRIB_SMD and _rect_dist(x, y, rect) < hr + 0.06:
                    return False
        if net == "+3V3" and _in2_not_3v3(x, y, 0.42):
            return False
        for n, rect, p_, ref in pads:
            if n == net:
                continue
            # Check layer match for tracks; vias span all layers
            if not is_via and not p_.IsOnLayer(layer):
                continue
            clr = TP_CLEAR + 0.05 if ref.startswith("TP") else CLEAR
            if _rect_dist(x, y, rect) < r + clr:
                return False
        for n, lyr, a, b, hw in segs:
            if n == net:
                continue
            if not is_via and lyr != layer:
                continue
            sclr = 0.34 if n.split("/")[-1].startswith(("SFP_RD", "SFP_TD")) else CLEAR
            if _seg_dist(x, y, a, b) < r + hw + sclr:
                return False
        for n, vx, vy, vrr in vias:
            if math.hypot(x - vx, y - vy) < r + vrr + (CLEAR if n != net else 0.16):
                return False
        return True

    def free_stub(net, layer, a, b, hw):
        n_steps = max(2, int(math.hypot(b[0] - a[0], b[1] - a[1]) / 0.06))
        for i in range(1, n_steps + 1):
            x = a[0] + (b[0] - a[0]) * i / n_steps
            y = a[1] + (b[1] - a[1]) * i / n_steps
            if not free_point(net, layer, x, y, hw, False):
                return False
        return True

    added, failed = 0, []
    order = sorted(board.GetFootprints(), key=lambda f: f.GetReference())
    for fp in order:
        ref = fp.GetReference()
        if ref.startswith(("J1", "J2", "H")):
            continue
        lay = B if fp.IsFlipped() else F
        for p in fp.Pads():
            net = p.GetNetname()
            if net not in ("GND", "+3V3") or p.GetAttribute() != pcbnew.PAD_ATTRIB_SMD:
                continue
            if (ref, p.GetNumber()) in SKIP:
                continue
            pp = p.GetPosition()
            px, py = _mm(pp.x) - ox, _mm(pp.y) - oy
            placed = False
            # Search outward in concentric rings for a clean via site
            for dist in (0.65, 0.80, 0.95, 1.15, 1.35, 1.60, 1.90, 2.25, 2.65):
                for k in range(24):
                    a = math.radians(15.0 * k)
                    vx, vy = px + dist * math.cos(a), py + dist * math.sin(a)
                    if free_point(net, lay, vx, vy, vr, True) and free_stub(net, lay, (px, py), (vx, vy), 0.10):
                        _track(board, mm, netinfo[net], lay, [(px, py), (vx, vy)], 0.22)
                        _via(board, mm, netinfo[net], vx, vy, *VIA_S)
                        segs.append((net, lay, (px, py), (vx, vy), 0.11))
                        vias.append((net, vx, vy, vr))
                        added += 1
                        placed = True
                        break
                if placed:
                    break
            if not placed:
                failed.append(f"{ref}.{p.GetNumber()}({net})")
    print(f"fanout: {added} vias placed" + (f"; FAILED: {failed}" if failed else ""))


# ---------------------------------------------------------------------------
# Copper Planes
# ---------------------------------------------------------------------------
def outer_zones(board, netinfo, mm):
    _zone(board, mm, netinfo["GND"], F, WHOLE)
    _zone(board, mm, netinfo["GND"], B, WHOLE)


def zones(board, netinfo, mm):
    gnd, p3 = netinfo["GND"], netinfo["+3V3"]
    outer_zones(board, netinfo, mm)
    _zone(board, mm, gnd, IN1, WHOLE)
    _zone(board, mm, p3, IN2, WHOLE, holes=[SERIAL_ISLAND, V11_ISLAND, VDDA_ISLAND])
    _zone(board, mm, gnd, IN2, SERIAL_ISLAND)
    _zone(board, mm, _net(netinfo, "PHY_1V1"), IN2, V11_ISLAND)
    _zone(board, mm, _net(netinfo, "VDDA"), IN2, VDDA_ISLAND)
    _zone(board, mm, netinfo[CHASSIS], F, CHASSIS_POUR, priority=2, clearance=0.3,
          holes=[CAGE_INNER], solid=True)
