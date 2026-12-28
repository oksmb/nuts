#!/usr/bin/env python3
"""
Generate the KiCad footprint and symbol for the Nuts SFP+ port:
TE 1888247-1 (20-pin SFP+ connector) + TE 2007194-1 (1x1 cage, PCI solder tail).

Every coordinate below comes from TE's customer drawings:
  C-2007194  rev D2, sheet 2  "Recommended PC board layout" + detail D (8:1)
  C-1888247  rev N1, sheet 3  "Recommended PCB layout detail, connector mounting side" (14:1)
The positions were measured from the drawings' vector geometry and every one of
TE's printed dimensions was checked against them (see check() at the bottom).

Coordinate frame (footprint origin): centre of the connector, i.e. midway
between the two pad rows and between the two locating posts. +x points from
the cage front (port opening, datum X) towards the back; +y as KiCad (down).
Viewed from the component side.

Run:  python3 gen_lib.py   (writes the whole project library, including this)
"""
import math
import os
import uuid

HERE = os.path.dirname(os.path.abspath(__file__))
NAME = "SFP_TE_1888247-1_2007194-1"

# ---- connector (C-1888247 sheet 3; C-2007194 detail D) ------------------
PAD_W, PAD_H = 2.00, 0.50  # 20X 2.00+-0.05 x 0.50+-0.03
PITCH = 0.80  # 18X 0.8
ROW_X = 4.10  # rows 8.20 apart
POST_Y = 4.80  # 2X dia 1.55 posts, 9.60 apart
POST_D = 1.55  # no plating called out: NPTH


def pin_pos(n):
    """Pins 1-10: row nearer the cage front; pins 11-20: rear row.
    Pin 1 is 1.40 from a post, pin 20 is 1.00 from the same post."""
    if 1 <= n <= 10:
        return (-ROW_X, -POST_Y + 1.40 + PITCH * (n - 1))
    return (ROW_X, -POST_Y + 1.00 + PITCH * (20 - n))


# Trace keep-out around each post (C-1888247 sheet 3, cross-hatched).
# Measured in the connector view and rotated into this frame.
def _post_keepout(sign):
    # view frame (xv along the rows, yv across); this frame: x = -yv, y = xv
    if sign > 0:
        view = [(3.99, -3.94), (5.75, -3.94), (5.75, 4.34), (4.39, 4.34),
                (4.39, 2.88), (3.85, 2.88), (3.85, -2.88), (3.99, -2.88)]
    else:
        view = [(-5.75, -3.94), (-4.39, -3.94), (-4.39, -2.88), (-3.85, -2.88),
                (-3.85, 2.88), (-3.99, 2.88), (-3.99, 4.34), (-5.75, 4.34)]
    return [(-yv, xv) for xv, yv in view]


# ---- cage (C-2007194 sheet 2) -------------------------------------------
DATUM_X = -35.40  # cage front reference: 34.5 from datum X to hole A
ROW_Y = 14.25 / 2  # tail rows 14.25 apart
CAGE_BACK = DATUM_X + 42.30
CAGE_HALF_W = 16.25 / 2
INNER_X0 = DATUM_X + 26.80  # inner area: component keep-out, traces allowed
INNER_X1 = DATUM_X + 41.30
INNER_HALF_W = ROW_Y - 1.00  # inside edge of the 2 mm tail pads

# Plated cage tails on 2 mm square chassis-ground pads ("11X 2", note 4)
HOLE_A = (-0.90, -ROW_Y)  # dia 0.85, datum A
TAILS_105 = [
    (DATUM_X + 4.5, -ROW_Y),  # datum B
    (DATUM_X + 4.5, -ROW_Y + 8.58),
    (DATUM_X + 9.5, ROW_Y),
    (DATUM_X + 14.5, -ROW_Y),
    (DATUM_X + 19.5, ROW_Y),
    (DATUM_X + 24.5, -ROW_Y),
    (DATUM_X + 24.5, -ROW_Y + 5.68),
    (DATUM_X + 24.5, -ROW_Y + 11.08),
    (DATUM_X + 29.5, ROW_Y),
    (DATUM_X + 39.5, ROW_Y),
]
# "9X dia 0.95, plating optional": made plated, chassis ground
TAILS_095 = [(-8.10, -ROW_Y), (-8.10, ROW_Y), (-3.40, -ROW_Y), (-3.40, ROW_Y),
             (1.60, -ROW_Y), (1.60, ROW_Y), (6.20, -POST_Y), (6.20, 0.0), (6.20, POST_Y)]
PAD_095 = 1.35

SFP_PINS = {
    1: "VeeT", 2: "TX_FAULT", 3: "TX_DISABLE", 4: "SDA", 5: "SCL",
    6: "MOD_ABS", 7: "RS0", 8: "RX_LOS", 9: "RS1", 10: "VeeR",
    11: "VeeR", 12: "RD-", 13: "RD+", 14: "VeeR", 15: "VccR",
    16: "VccT", 17: "VeeT", 18: "TD+", 19: "TD-", 20: "VeeT",
}


def u():
    """Deterministic UUIDs, so regenerating gives an identical file."""
    u.n += 1
    return str(uuid.uuid5(uuid.NAMESPACE_URL, f"nuts/{NAME}/{u.n}"))


u.n = 0


def f(v):
    s = f"{v:.4f}".rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s


def line(x0, y0, x1, y1, layer, w=0.1):
    return f'\t(fp_line (start {f(x0)} {f(y0)}) (end {f(x1)} {f(y1)}) (stroke (width {f(w)}) (type solid)) (layer "{layer}") (uuid "{u()}"))'


def rect(x0, y0, x1, y1, layer, w=0.1):
    return f'\t(fp_rect (start {f(x0)} {f(y0)}) (end {f(x1)} {f(y1)}) (stroke (width {f(w)}) (type solid)) (fill none) (layer "{layer}") (uuid "{u()}"))'


def text(kind, s, x, y, layer, size=1.0, hide=False):
    h = " (hide yes)" if hide else ""
    if kind == "user":
        return f'\t(fp_text user "{s}" (at {f(x)} {f(y)}) (layer "{layer}") (uuid "{u()}") (effects (font (size {f(size)} {f(size)}) (thickness {f(max(0.15, size * 0.15))}))))'
    return f'\t(property "{kind}" "{s}" (at {f(x)} {f(y)} 0) (layer "{layer}"){h} (uuid "{u()}") (effects (font (size {f(size)} {f(size)}) (thickness {f(max(0.15, size * 0.15))}))))'


def keepout(name, pts, tracks, vias, pads, pour, footprints, layers='"F.Cu"'):
    al = lambda b: "allowed" if b else "not_allowed"
    poly = " ".join(f"(xy {f(x)} {f(y)})" for x, y in pts)
    return (f'\t(zone (net 0) (net_name "") (layers {layers}) (uuid "{u()}") (name "{name}") (hatch edge 0.5)\n'
            f'\t\t(connect_pads (clearance 0)) (min_thickness 0.25) (filled_areas_thickness no)\n'
            f'\t\t(keepout (tracks {al(tracks)}) (vias {al(vias)}) (pads {al(pads)}) (copperpour {al(pour)}) (footprints {al(footprints)}))\n'
            f'\t\t(fill (thermal_gap 0.5) (thermal_bridge_width 0.5))\n'
            f'\t\t(polygon (pts {poly})))')


def box(x0, y0, x1, y1):
    return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]


def footprint():
    o = []
    o.append(f'(footprint "{NAME}"')
    o.append('\t(version 20240108) (generator "nuts_gen_sfp") (generator_version "1")')
    o.append('\t(layer "F.Cu")')
    o.append('\t(descr "SFP+ host port: TE 1888247-1 20-pin connector with TE 2007194-1 1x1 cage (PCI solder tail). '
             'Layout per TE C-2007194 rev D2 sheet 2 and C-1888247 rev N1 sheet 3. Board edge on datum X '
             '(Dwgs.User). TE: board >= 1.5 mm thick.")')
    o.append('\t(tags "SFP SFP+ cage connector TE 1888247 2007194")')
    o.append(text("Reference", "J1", -14.0, -9.6, "F.SilkS"))
    o.append(text("Value", NAME, -14.0, 9.6, "F.Fab"))
    o.append(text("Footprint", "", 0, 0, "F.Fab", hide=True))
    o.append(text("Datasheet", "TE C-2007194, C-1888247", 0, 0, "F.Fab", hide=True))
    o.append(text("Description", "SFP+ connector and cage", 0, 0, "F.Fab", hide=True))
    o.append('\t(attr through_hole)')

    # fabrication: cage outline on the board, datum X, connector outline
    o.append(rect(DATUM_X, -CAGE_HALF_W, CAGE_BACK, CAGE_HALF_W, "F.Fab"))
    o.append(rect(-ROW_X - 1.6, -POST_Y - 1.2, ROW_X + 1.6, POST_Y + 1.2, "F.Fab"))
    o.append(text("user", "${REFERENCE}", -14.0, 0, "F.Fab"))
    o.append(line(DATUM_X, -12, DATUM_X, 12, "Dwgs.User", 0.15))
    o.append(text("user", "BOARD EDGE = DATUM X", DATUM_X + 0.8, -11.0, "Dwgs.User", 0.8))
    o.append(text("user", "cage front overhangs this edge", DATUM_X + 0.8, 11.0, "Dwgs.User", 0.8))
    o.append(text("user", "pads/vias in hatched area: chassis ground only", -18.0, -12.6, "Cmts.User", 0.8))

    # silkscreen: cage outline, kept 0.2 mm outside, pin 1 mark
    s = 0.2
    o.append(line(DATUM_X + 0.5, -CAGE_HALF_W - s, CAGE_BACK + s, -CAGE_HALF_W - s, "F.SilkS", 0.12))
    o.append(line(DATUM_X + 0.5, CAGE_HALF_W + s, CAGE_BACK + s, CAGE_HALF_W + s, "F.SilkS", 0.12))
    o.append(line(CAGE_BACK + s, -CAGE_HALF_W - s, CAGE_BACK + s, CAGE_HALF_W + s, "F.SilkS", 0.12))
    p1x, p1y = pin_pos(1)
    o.append(f'\t(fp_circle (center {f(p1x - 1.6)} {f(p1y)}) (end {f(p1x - 1.4)} {f(p1y)}) (stroke (width 0.2) (type solid)) (fill solid) (layer "F.SilkS") (uuid "{u()}"))')

    # courtyard: the cage on the board (the overhang is off-board)
    c = 0.25
    o.append(rect(DATUM_X, -CAGE_HALF_W - c, CAGE_BACK + c, CAGE_HALF_W + c, "F.CrtYd", 0.05))

    # connector pads
    for n in range(1, 21):
        x, y = pin_pos(n)
        o.append(f'\t(pad "{n}" smd rect (at {f(x)} {f(y)}) (size {f(PAD_W)} {f(PAD_H)}) (layers "F.Cu" "F.Paste" "F.Mask") (uuid "{u()}"))')
    # locating posts
    for sy in (-1, 1):
        o.append(f'\t(pad "" np_thru_hole circle (at 0 {f(sy * POST_Y)}) (size {f(POST_D)} {f(POST_D)}) (drill {f(POST_D)}) (layers "*.Cu" "*.Mask") (uuid "{u()}"))')
    # cage tails: pad "SH" = chassis ground
    x, y = HOLE_A
    o.append(f'\t(pad "SH" thru_hole rect (at {f(x)} {f(y)}) (size 2 2) (drill 0.85) (layers "*.Cu" "*.Mask") (uuid "{u()}"))')
    for x, y in TAILS_105:
        o.append(f'\t(pad "SH" thru_hole rect (at {f(x)} {f(y)}) (size 2 2) (drill 1.05) (layers "*.Cu" "*.Mask") (uuid "{u()}"))')
    for x, y in TAILS_095:
        o.append(f'\t(pad "SH" thru_hole circle (at {f(x)} {f(y)}) (size {f(PAD_095)} {f(PAD_095)}) (drill 0.95) (layers "*.Cu" "*.Mask") (uuid "{u()}"))')

    # keep-outs
    # cage "cross hatched area": component and trace keep-out except chassis ground
    ring = [
        ("cage_front", box(DATUM_X, -CAGE_HALF_W, INNER_X0, CAGE_HALF_W)),
        ("cage_top", box(INNER_X0, -CAGE_HALF_W, CAGE_BACK, -INNER_HALF_W)),
        ("cage_bottom", box(INNER_X0, INNER_HALF_W, CAGE_BACK, CAGE_HALF_W)),
        ("cage_back", box(INNER_X1, -INNER_HALF_W, CAGE_BACK, INNER_HALF_W)),
    ]
    for name, pts in ring:
        o.append(keepout(name, pts, tracks=False, vias=False, pads=True, pour=True, footprints=False))
    # cage inner area: component keep-out, traces allowed
    o.append(keepout("cage_inner", box(INNER_X0, -INNER_HALF_W, INNER_X1, INNER_HALF_W),
                     tracks=True, vias=True, pads=True, pour=True, footprints=False))
    # connector: trace keep-out around the posts
    for sign in (1, -1):
        o.append(keepout("post_" + ("pos" if sign > 0 else "neg"), _post_keepout(sign),
                         tracks=False, vias=False, pads=True, pour=False, footprints=True))
    o.append(")")
    return "\n".join(o) + "\n"


def symbol():
    """Complete symbol library containing only SFP_Host (see gen_lib.py for
    the project library, which embeds symbol_block())."""
    return '(kicad_symbol_lib (version 20231120) (generator "nuts_gen_sfp") (generator_version "1")\n' + symbol_block() + ")\n"


def symbol_block():
    # pins 1-10 left, 11-20 right, SH bottom
    pins = []
    for n in range(1, 11):
        pins.append((n, -12.7, 12.7 - 2.54 * (n - 1), 0))
    for n in range(11, 21):
        pins.append((n, 12.7, 12.7 - 2.54 * (20 - n), 180))
    def etype(n):
        name = SFP_PINS[n]
        if name.startswith("Vee"):
            return "power_in"
        if name.startswith("Vcc"):
            return "power_in"
        return "passive"
    lines = ['\t(symbol "SFP_Host" (pin_names (offset 1.016)) (exclude_from_sim no) (in_bom yes) (on_board yes)',
             '\t\t(property "Reference" "J" (at -2.54 16.51 0) (effects (font (size 1.27 1.27)) (justify right)))',
             '\t\t(property "Value" "SFP_Host" (at 0 16.51 0) (effects (font (size 1.27 1.27)) (justify left)))',
             f'\t\t(property "Footprint" "nuts:{NAME}" (at 0 -21.59 0) (effects (font (size 1.27 1.27)) (hide yes)))',
             '\t\t(property "Datasheet" "SFF-8431 / INF-8074i" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))',
             '\t\t(property "Description" "SFP/SFP+ host connector with cage; SH = cage (chassis ground)" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))',
             '\t\t(symbol "SFP_Host_0_1" (rectangle (start -10.16 15.24) (end 10.16 -15.24) (stroke (width 0.254) (type default)) (fill (type background))))',
             '\t\t(symbol "SFP_Host_1_1"']
    for n, x, y, rot in pins:
        lines.append(f'\t\t\t(pin {etype(n)} line (at {f(x)} {f(y)} {rot}) (length 2.54) (name "{SFP_PINS[n]}" (effects (font (size 1.27 1.27)))) (number "{n}" (effects (font (size 1.27 1.27)))))')
    lines.append('\t\t\t(pin passive line (at 0 -17.78 90) (length 2.54) (name "SH" (effects (font (size 1.27 1.27)))) (number "SH" (effects (font (size 1.27 1.27)))))')
    lines.append('\t\t)')
    lines.append('\t)')
    return "\n".join(lines) + "\n"


def check():
    """Every printed TE dimension, recomputed from the coordinates above."""
    def near(a, b, tol=0.011):
        assert abs(a - b) <= tol, (a, b)
    p = {n: pin_pos(n) for n in range(1, 21)}
    near(p[11][0] - p[1][0], 8.20)                       # row spacing
    near(p[2][1] - p[1][1], 0.80)                        # pitch
    near(p[1][1] - (-POST_Y), 1.40)                      # pin 1 to post
    near(p[20][1] - (-POST_Y), 1.00)                     # pin 20 to post
    near(2 * POST_Y, 9.60)
    near(p[1][1] - p[20][1], 0.40)                       # stagger
    near(p[10][1] - (-ROW_Y), 10.925, 0.006)             # 10.93 (detail D)
    near(p[11][1] - (-ROW_Y), 10.525, 0.006)             # 10.53 (detail D)
    near(POST_Y - (-ROW_Y), 11.925, 0.006)               # 11.93
    near(HOLE_A[0] - DATUM_X, 34.5)
    near(HOLE_A[0] - p[1][0], 3.2)                       # detail D 3.2
    near(p[11][0] - HOLE_A[0], 5.0)                      # detail D 5
    near(TAILS_095[6][0] - HOLE_A[0], 7.1)               # detail D 7.1
    near(0 - HOLE_A[0], 0.9)                             # detail D 0.9
    near(TAILS_105[5][0] - TAILS_105[3][0], 10)          # 3X 10
    near(HOLE_A[0] - TAILS_105[5][0], 10)
    near(TAILS_105[9][0] - TAILS_105[8][0], 10)
    near(HOLE_A[0] - TAILS_095[0][0], 7.2)
    near(TAILS_095[4][0] - HOLE_A[0], 2.5)
    near(HOLE_A[0] - TAILS_095[2][0], 2.5)
    near(INNER_X0 - DATUM_X, 26.8)
    near(INNER_X1 - DATUM_X, 41.3)
    near(CAGE_BACK - DATUM_X, 42.3)
    near(2 * CAGE_HALF_W, 16.25)
    near(2 * ROW_Y, 14.25)
    assert len(TAILS_105) + 1 == 11 and len(TAILS_095) == 9
    # copper clearances between different pads (same-net SH pads may touch)
    pads = [(f"P{n}", *pin_pos(n), PAD_W / 2, PAD_H / 2) for n in range(1, 21)]
    pads += [("SH", *HOLE_A, 1, 1)] + [("SH", x, y, 1, 1) for x, y in TAILS_105]
    pads += [("SH", x, y, PAD_095 / 2, PAD_095 / 2) for x, y in TAILS_095]
    gap = 99
    for i in range(len(pads)):
        for j in range(i + 1, len(pads)):
            a, b = pads[i], pads[j]
            if a[0] == b[0] == "SH":
                continue
            dx = abs(a[1] - b[1]) - a[3] - b[3]
            dy = abs(a[2] - b[2]) - a[4] - b[4]
            gap = min(gap, max(dx, dy))
    assert gap >= 0.25, gap
    return gap


if __name__ == "__main__":
    g = check()
    os.makedirs(os.path.join(HERE, "nuts.pretty"), exist_ok=True)
    with open(os.path.join(HERE, "nuts.pretty", NAME + ".kicad_mod"), "w") as fh:
        fh.write(footprint())
    print(f"all TE dimensions reproduced; smallest pad-to-pad gap {g:.2f} mm")
    print("symbol library: run gen_lib.py")
