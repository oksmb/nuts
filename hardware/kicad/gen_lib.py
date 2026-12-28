#!/usr/bin/env python3
"""
Generate the Nuts project library:

  nuts.kicad_sym   SFP_Host, YT8531SH, TPS22918DBV, TPS2553DBV, LM66200DRL
  nuts.pretty/     SFP_TE_1888247-1_2007194-1, FlipperZero_GPIO_RightAngle, SWD_Pads_1x04_P2.54mm

Sources:
  SFP_Host / SFP footprint  TE C-2007194 rev D2, C-1888247 rev N1   (gen_sfp.py)
  YT8531SH                  Motorcomm YT8531SH/SC datasheet draft 04, figure 2 and table 1
  TPS22918DBV               TI SLVSD76C, pin functions (SOT-23-6)
  TPS2553DBV                TI SLVS841G, figure 5-1 and table 5-1 (SOT-23-6)
  LM66200DRL                TI SLVSG04 (Nov 2021), table 5-1 pin functions (SOT-5X3 = SOT-583, 8 pins)
  Flipper GPIO              Flipper drawing "External module (B9)", 14.09.2021

Run:  python3 gen_lib.py
"""
import os
import re
import uuid

import gen_sfp

HERE = os.path.dirname(os.path.abspath(__file__))
f = gen_sfp.f


# ---------------------------------------------------------------------------
# symbol helpers
# ---------------------------------------------------------------------------
def pin(etype, x, y, rot, name, number, length=2.54, hide=False):
    h = " (hide yes)" if hide else ""
    return (f'\t\t\t(pin {etype} line (at {f(x)} {f(y)} {rot}) (length {f(length)}){h}'
            f' (name "{name}" (effects (font (size 1.27 1.27))))'
            f' (number "{number}" (effects (font (size 1.27 1.27)))))')


def symbol(name, ref, value, footprint, datasheet, descr, box, pins, ref_at, val_at):
    x0, y0, x1, y1 = box
    out = [f'\t(symbol "{name}" (pin_names (offset 1.016)) (exclude_from_sim no) (in_bom yes) (on_board yes)',
           f'\t\t(property "Reference" "{ref}" (at {f(ref_at[0])} {f(ref_at[1])} 0) (effects (font (size 1.27 1.27)) (justify left)))',
           f'\t\t(property "Value" "{value}" (at {f(val_at[0])} {f(val_at[1])} 0) (effects (font (size 1.27 1.27)) (justify left)))',
           f'\t\t(property "Footprint" "{footprint}" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))',
           f'\t\t(property "Datasheet" "{datasheet}" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))',
           f'\t\t(property "Description" "{descr}" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))',
           f'\t\t(symbol "{name}_0_1" (rectangle (start {f(x0)} {f(y0)}) (end {f(x1)} {f(y1)}) (stroke (width 0.254) (type default)) (fill (type background))))',
           f'\t\t(symbol "{name}_1_1"']
    out += pins
    out += ['\t\t)', '\t)']
    return "\n".join(out) + "\n"


# ---------------------------------------------------------------------------
# YT8531SH (QFN-48 6x6 + exposed pad), Motorcomm YT8531SH/YT8531SC datasheet draft 04 (2021-12-28),
# figure 2 and table 1. Pins 45/46 swap XTAL_I / XTAL_O between package versions A and B: the
# crystal between them does not care which is which.
# ---------------------------------------------------------------------------
def sym_yt8531s():
    W = 17.78  # half width of the body
    L = 5.08  # pin length
    left = [  # MAC side, top to bottom; None = gap
        ("input", "TX_CLK", 21), ("input", "TX_CTL", 20), ("input", "TXD0", 19),
        ("input", "TXD1", 18), ("input", "TXD2", 17), ("input", "TXD3", 16), None,
        ("output", "RX_CLK/PHYAD1", 28), ("output", "RX_CTL/PHYAD2", 27), ("output", "RXD0/RXDLY", 26),
        ("output", "RXD1/CFG_MODE0", 25), ("output", "RXD2/CFG_MODE1", 24), ("output", "RXD3/CFG_MODE2", 23), None,
        ("input", "MDC", 14), ("bidirectional", "MDIO", 15), ("input", "~{RESET}", 13),
        ("open_collector", "~{INT}/~{PME}", 34), None,
        ("bidirectional", "LED0/PHYAD0", 35), ("bidirectional", "LED1/CFG_LDO0", 36),
        ("bidirectional", "LED2/CFG_LDO1", 37),
    ]
    right = [  # media side
        ("input", "HSIP", 38), ("input", "HSIN", 39), ("output", "HSOP", 40), ("output", "HSON", 41), None,
        ("bidirectional", "TRXP0", 2), ("bidirectional", "TRXN0", 3),
        ("bidirectional", "TRXP1", 5), ("bidirectional", "TRXN1", 6),
        ("bidirectional", "TRXP2", 7), ("bidirectional", "TRXN2", 8),
        ("bidirectional", "TRXP3", 10), ("bidirectional", "TRXN3", 11), None,
        ("passive", "XTAL_I/XTAL_O", 45), ("passive", "XTAL_O/XTAL_I", 46), ("output", "CLKOUT", 44),
        ("passive", "RBIAS", 48), None,
        ("no_connect", "NC", 42), ("no_connect", "RESERVED", 33),
    ]
    top = [  # supplies, left to right
        ("power_in", "AVDD33", 1), ("power_in", "AVDD33", 12), ("power_in", "DVDD33", 30),
        ("power_in", "DVDD_RGMII", 29), ("power_in", "VDD33_LX", 31), None,
        ("power_out", "LX", 32), None,
        ("power_in", "AVDDL", 4), ("power_in", "AVDDL", 9), ("power_in", "AVDDL", 47), ("power_in", "DVDDL", 22),
    ]
    bottom = [("passive", "RESERVED_G", 43), None, ("power_in", "GND", 49)]
    pins = []
    W = max(W, 2.54 * (len(top) // 2 + 2))
    top_room, bottom_room = 15.24, 12.7
    H = (2.54 * (len(left) - 1) + top_room + bottom_room) / 2
    H = 2.54 * round(H / 2.54 + 0.49)
    y = H - top_room
    for p in left:
        if p:
            pins.append(pin(p[0], -W - L, y, 0, p[1], p[2], L))
        y -= 2.54
    y = H - top_room
    for p in right:
        if p:
            pins.append(pin(p[0], W + L, y, 180, p[1], p[2], L))
        y -= 2.54
    x = -2.54 * (len(top) - 1) / 2
    x = 2.54 * round(x / 2.54)
    for p in top:
        if p:
            pins.append(pin(p[0], x, H + L, 270, p[1], p[2], L))
        x += 2.54
    x = -2.54 * (len(bottom) - 1) / 2
    x = 2.54 * round(x / 2.54)
    for p in bottom:
        if p:
            pins.append(pin(p[0], x, -H - L, 90, p[1], p[2], L))
        x += 2.54
    numbers = sorted(int(p.split('(number "')[1].split('"')[0]) for p in pins)
    assert numbers == list(range(1, 50)), numbers
    return symbol("YT8531SH", "U", "YT8531SH-CA",
                  "nuts:QFN-48-1EP_6x6mm_P0.4mm_EP4.3x4.3mm_ThermalVias_D0.3",
                  "https://www.lcsc.com/product-detail/Ethernet-ICs_Motorcomm-YT8531SH-CA_C20415433.html",
                  "Gigabit Ethernet PHY with SGMII/1000BASE-X SerDes; SGMII <-> RGMII bridge mode. QFN-48 6x6 "
                  "(pin 49 = exposed pad)",
                  (-W, -H, W, H), pins, (-W, H + 1.27 + 0.6 + L + 6), (-W, -H - L - 2.6))


# ---------------------------------------------------------------------------
# TPS22918DBV (SOT-23-6)
# ---------------------------------------------------------------------------
def sym_tps22918():
    pins = [
        pin("power_in", -10.16, 2.54, 0, "VIN", 1),
        pin("input", -10.16, -2.54, 0, "ON", 3),
        pin("power_out", 10.16, 2.54, 180, "VOUT", 6),
        pin("passive", 10.16, 0, 180, "QOD", 5),
        pin("passive", 10.16, -2.54, 180, "CT", 4),
        pin("power_in", 0, -7.62, 90, "GND", 2),
    ]
    return symbol("TPS22918DBV", "U", "TPS22918DBV", "Package_TO_SOT_SMD:SOT-23-6",
                  "https://www.ti.com/lit/ds/symlink/tps22918.pdf",
                  "5.5 V 2 A 52 mOhm load switch, adjustable rise time, quick output discharge, SOT-23-6",
                  (-7.62, -5.08, 7.62, 5.08), pins, (-7.62, 6.35), (-7.62, -10.16))


# ---------------------------------------------------------------------------
# TPS2553DBV (SOT-23-6): current-limited load switch, EN active high, auto-retry
# ---------------------------------------------------------------------------
def sym_tps2553():
    pins = [
        pin("power_in", -10.16, 2.54, 0, "IN", 1),
        pin("input", -10.16, -2.54, 0, "EN", 3),
        pin("power_out", 10.16, 2.54, 180, "OUT", 6),
        pin("open_collector", 10.16, 0, 180, "~{FAULT}", 4),
        pin("passive", 10.16, -2.54, 180, "ILIM", 5),
        pin("power_in", 0, -7.62, 90, "GND", 2),
    ]
    return symbol("TPS2553DBV", "U", "TPS2553DBV", "Package_TO_SOT_SMD:SOT-23-6",
                  "https://www.ti.com/lit/ds/symlink/tps2553.pdf",
                  "6.5 V current-limited load switch, 75-1700 mA set by RILIM, 85 mOhm, EN active high, "
                  "FAULT open drain, auto-retry, SOT-23-6",
                  (-7.62, -5.08, 7.62, 5.08), pins, (-7.62, 6.35), (-7.62, -10.16))


# ---------------------------------------------------------------------------
# LM66200 dual ideal diode (DRL: SOT-5X3 / SOT-583, 8 pins)
# ---------------------------------------------------------------------------
def sym_lm66200():
    pins = [
        pin("power_in", -10.16, 2.54, 0, "VIN1", 3),
        pin("power_in", -10.16, 0, 0, "VIN2", 6),
        pin("input", -10.16, -2.54, 0, "~{ON}", 4),
        pin("power_out", 10.16, 2.54, 180, "VOUT", 2),
        pin("passive", 10.16, 2.54, 180, "VOUT", 7, hide=True),
        pin("open_collector", 10.16, -2.54, 180, "ST", 8),
        pin("power_in", 0, -7.62, 90, "GND", 1),
        pin("passive", 0, -7.62, 90, "GND", 5, hide=True),
    ]
    return symbol("LM66200DRL", "U", "LM66200", "Package_TO_SOT_SMD:SOT-583-8",
                  "https://www.ti.com/lit/ds/symlink/lm66200.pdf",
                  "Dual ideal diode, 1.6-5.5 V, 2.5 A per channel, 40 mOhm, higher input wins; ON active low; ST open drain (high = VIN1)",
                  (-7.62, -5.08, 7.62, 5.08), pins, (-7.62, 6.35), (-7.62, -10.16))


# ---------------------------------------------------------------------------
# Flipper Zero GPIO footprint (right-angle headers, single row)
# ---------------------------------------------------------------------------
def fp_flipper():
    u = gen_sfp.u
    name = "FlipperZero_GPIO_RightAngle"
    xs = [2.54 * i for i in range(8)] + [17.78 + 17.78 + 2.54 * i for i in range(10)]
    assert abs(xs[7] - 17.78) < 1e-9 and abs(xs[8] - xs[7] - 17.78) < 1e-9 and abs(xs[17] - xs[8] - 22.86) < 1e-9
    o = [f'(footprint "{name}"',
         '\t(version 20240108) (generator "nuts_gen_lib") (generator_version "1")',
         '\t(layer "F.Cu")',
         '\t(descr "Flipper Zero GPIO: 1x8 + 1x10 right-angle 2.54 mm headers in one row, pins 1-8 and 9-18, '
         '17.78 mm from pin 8 to pin 9. Per Flipper drawing External module (B9), 14.09.2021, which gives 0.9 mm holes; '
         '1.0 mm here, the usual size for 0.64 mm square pins (0.9 mm across the corners), with room for the fab\'s '
         'hole tolerance.")',
         '\t(tags "Flipper Zero GPIO header right angle")',
         gen_sfp.text("Reference", "J2", 0, -3.2, "F.SilkS"),
         gen_sfp.text("Value", name, 29.2, 3.2, "F.Fab"),
         gen_sfp.text("Footprint", "", 0, 0, "F.Fab", hide=True),
         gen_sfp.text("Datasheet", "https://docs.flipper.net/zero/development/hardware/modules-blueprints", 0, 0, "F.Fab", hide=True),
         gen_sfp.text("Description", "Flipper Zero GPIO header", 0, 0, "F.Fab", hide=True),
         '\t(attr through_hole)']
    for n, x in enumerate(xs, 1):
        shape = "rect" if n == 1 else "oval"
        o.append(f'\t(pad "{n}" thru_hole {shape} (at {f(x)} 0) (size 1.8 1.8) (drill 1.0) (layers "*.Cu" "*.Mask") (uuid "{u()}"))')
    for a, b in ((xs[0], xs[7]), (xs[8], xs[17])):
        o.append(gen_sfp.rect(a - 1.27, -1.27, b + 1.27, 1.27, "F.Fab"))
        o.append(gen_sfp.rect(a - 1.4, -1.4, b + 1.4, 0.95, "F.SilkS", 0.12))
        o.append(gen_sfp.rect(a - 1.6, -1.6, b + 1.6, 1.6, "F.CrtYd", 0.05))
    o.append(gen_sfp.text("user", "1", -2.4, 0, "F.SilkS", 1.0))
    o.append(gen_sfp.text("user", "header bodies and board edge: Flipper drawing B9", 29.2, 4.6, "Dwgs.User", 0.8))
    o.append(")")
    return "\n".join(o) + "\n"


# SWD: four pads on the bottom side (pogo pins or soldered wires to a WCH-LinkE; it needs no
# reset line, and NRST is on the Flipper header's pin 7)
# ---------------------------------------------------------------------------
def fp_swd():
    u = gen_sfp.u
    name = "SWD_Pads_1x04_P2.54mm"
    o = [f'(footprint "{name}"',
         '\t(version 20240108) (generator "nuts_gen_lib") (generator_version "1")',
         '\t(layer "F.Cu")',
         '\t(descr "SWD programming pads, 1x4 at 2.54 mm, 1.6 mm round SMD (pogo pins or soldered wires); '
         'placed on the bottom side")',
         '\t(tags "SWD debug pads")',
         gen_sfp.text("Reference", "J3", 3.81, -2.6, "F.SilkS"),
         gen_sfp.text("Value", name, 3.81, 2.6, "F.Fab"),
         gen_sfp.text("Footprint", "", 0, 0, "F.Fab", hide=True),
         gen_sfp.text("Datasheet", "", 0, 0, "F.Fab", hide=True),
         gen_sfp.text("Description", "SWD pads", 0, 0, "F.Fab", hide=True),
         '\t(attr smd)']
    for n in range(4):
        o.append(f'\t(pad "{n + 1}" smd circle (at {f(2.54 * n)} 0) (size 1.6 1.6) (layers "F.Cu" "F.Mask") (uuid "{u()}"))')
    # pin names above the pads when flipped onto B.Cu at rot=180 (local +y maps to board -y, clear of bottom edge!)
    for n, label in enumerate(("3V3", "GND", "DIO", "CLK")):
        o.append(gen_sfp.text("user", label, 2.54 * n, 1.60, "F.SilkS", 0.8))
    # the debugger must not feed 3V3 into a board that has its own supply
    o.append(gen_sfp.text("user", "3V3 only if unpowered", 3.81, 3.05, "F.SilkS", 0.8))
    o.append(gen_sfp.rect(-1.3, -1.3, 2.54 * 3 + 1.3, 3.7, "F.CrtYd", 0.05))
    o.append(")")
    return "\n".join(o) + "\n"


USB_C = "USB_C_Receptacle_HRO_TYPE-C-31-M-12"


def fp_usb_c():
    """KiCad's HRO TYPE-C-31-M-12, with the silkscreen trimmed where the receptacle overhangs
    the board edge (its front line and the last part of its sides would print off the board)."""
    t = open(f"/usr/share/kicad/footprints/Connector_USB.pretty/{USB_C}.kicad_mod").read()
    blocks = re.split(r"(?m)^(?=\t\(fp_line\n)", t)
    out, n = [], 0
    for b in blocks:
        if b.startswith("\t(fp_line") and '(layer "F.SilkS")' in b:
            if "(start -4.7 3.9)" in b:
                n += 1
                b = b[b.index("\n\t)\n") + 4:]          # drop the front line, keep what follows
            elif re.search(r"\(start -?4\.7 2\)", b) and re.search(r"\(end -?4\.7 3\.9\)", b):
                n += 1
                b = re.sub(r"\(end (-?4\.7) 3\.9\)", r"(end \1 2.9)", b)
        out.append(b)
    t = "".join(out)
    assert n == 3, "USB-C footprint changed upstream"
    # paste over the four shell legs (pin-in-paste): reflow solders them, as JLC's Economic
    # assembly does no hand or wave soldering afterwards
    t, k = re.subn(r'(\(pad "(?:S1|SH)" thru_hole oval\n(?:\t\t[^\n]*\n)*?\t\t\(layers "\*\.Cu" "\*\.Mask")\)',
                   r'\1 "F.Paste")', t)
    assert k == 4, "USB-C shell pads changed upstream"
    return t.replace('(descr "', '(descr "Silkscreen trimmed at the board edge; paste on the shell legs (Nuts). ', 1)


def fp_tooling_hole():
    """JLCPCB Economic PCBA tooling hole: 1.152 mm (45.4 mil) round NPTH with 0.148 mm solder mask expansion."""
    name = "JLCPCB_ToolingHole_1.152mm"
    o = [f'(footprint "{name}"', '\t(version 20240108)', '\t(generator "nuts_gen_lib")', '\t(layer "F.Cu")',
         '\t(descr "JLCPCB Economic PCBA tooling hole: 1.152 mm NPTH, 0.148 mm mask expansion")',
         gen_sfp.text("Reference", "TH**", 0, -1.3, "F.Fab", 0.8, hide=True),
         gen_sfp.text("Value", name, 0, 1.3, "F.Fab", 0.8, hide=True),
         gen_sfp.text("Footprint", "", 0, 0, "F.Fab", hide=True),
         gen_sfp.text("Datasheet", "", 0, 0, "F.Fab", hide=True),
         gen_sfp.text("Description", "JLCPCB 1.152 mm tooling hole", 0, 0, "F.Fab", hide=True),
         '\t(attr board_only exclude_from_pos_files exclude_from_bom)',
         f'\t(pad "" np_thru_hole circle (at 0 0) (size 1.152 1.152) (drill 1.152) (layers "*.Cu" "*.Mask") (solder_mask_margin 0.148) (uuid "{gen_sfp.u()}"))',
         ')']
    return "\n".join(o) + "\n"


def main():
    gen_sfp.check()
    pretty = os.path.join(HERE, "nuts.pretty")
    os.makedirs(pretty, exist_ok=True)
    with open(os.path.join(pretty, gen_sfp.NAME + ".kicad_mod"), "w") as fh:
        fh.write(gen_sfp.footprint())
    with open(os.path.join(pretty, "FlipperZero_GPIO_RightAngle.kicad_mod"), "w") as fh:
        fh.write(fp_flipper())
    with open(os.path.join(pretty, "SWD_Pads_1x04_P2.54mm.kicad_mod"), "w") as fh:
        fh.write(fp_swd())
    with open(os.path.join(pretty, USB_C + ".kicad_mod"), "w") as fh:
        fh.write(fp_usb_c())
    with open(os.path.join(pretty, "JLCPCB_ToolingHole_1.152mm.kicad_mod"), "w") as fh:
        fh.write(fp_tooling_hole())
    with open(os.path.join(HERE, "nuts.kicad_sym"), "w") as fh:
        fh.write('(kicad_symbol_lib (version 20231120) (generator "nuts_gen_lib") (generator_version "1")\n')
        fh.write(gen_sfp.symbol_block())
        fh.write(sym_yt8531s())
        fh.write(sym_tps22918())
        fh.write(sym_tps2553())
        fh.write(sym_lm66200())
        fh.write(")\n")
    print("wrote nuts.kicad_sym and nuts.pretty/")


if __name__ == "__main__":
    main()
