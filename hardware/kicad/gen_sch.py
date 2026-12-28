#!/usr/bin/env python3
"""
Generate the Nuts schematic (KiCad 8/9) from the connection tables in
docs/HARDWARE.md and the parts list in docs/bom.csv.

  python3 gen_sch.py           writes nuts.kicad_pro/.kicad_sch and the 5 sheets
  python3 check_sch.py         ERC + netlist comparison against NETS below

Every net is written down once, here, as {reference: {pin: net}}. The
schematic is drawn from that, and check_sch.py compares KiCad's exported
netlist with it, so a drawing error cannot silently change a connection.
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import kischgen as K  # noqa: E402

REV = "C"
DATE = "2026-12-02"

# ---- footprints -------------------------------------------------------------
R0402 = "Resistor_SMD:R_0402_1005Metric"
R0603 = "Resistor_SMD:R_0603_1608Metric"
C0402 = "Capacitor_SMD:C_0402_1005Metric"
C0603 = "Capacitor_SMD:C_0603_1608Metric"
C0805 = "Capacitor_SMD:C_0805_2012Metric"
LED0603 = "LED_SMD:LED_0603_1608Metric"
FB0603 = "Inductor_SMD:L_0603_1608Metric"
L4018 = "Inductor_SMD:L_Taiyo-Yuden_NR-40xx"
L2520 = "Inductor_SMD:L_1008_2520Metric"
XTAL = "Crystal:Crystal_SMD_3225-4Pin_3.2x2.5mm"
# WCH QFN68 drawing: exposed pad 5.6 (+0.6/-0.3) mm; a 5.2 mm land stays clear of the 0.4 mm-pitch pins
QFN68 = "Package_DFN_QFN:QFN-68-1EP_8x8mm_P0.4mm_EP5.2x5.2mm"

MPN = {
    "U1": ("WCH", "CH32V307WCU6"),
    "U2": ("Motorcomm", "YT8531SH-CA"),
    "L4": ("Murata", "DFE252012P-2R2M=P2"),
    "U3": ("Texas Instruments", "TLV62569DBVR"),
    "U4": ("Texas Instruments", "TPS2553DBVR"),
    "J1": ("TE Connectivity", "1888247-1 + cage 2007194-1"),
    "Y1": ("SJK", "7U25000E20UCG"),
    "Y2": ("SJK", "7U25000E20UCG"),
    "L1": ("Murata", "DFE252012F-1R0M=P2"),
    "L2": ("Murata", "DFE252012F-1R0M=P2"),
    "L3": ("Murata", "DFE252012P-2R2M=P2"),
    "FB1": ("Murata", "BLM18PG121SN1D"),
    "D1": ("Wurth Elektronik", "1312020030000"),
    "D2": ("Wurth Elektronik", "1312020030000"),
    "D3": ("Wurth Elektronik", "1312020030000"),
    "D4": ("Wurth Elektronik", "1312020030000"),
    "D5": ("Wurth Elektronik", "1312020030000"),
    "J4": ("HRO (Korean Hroparts)", "TYPE-C-31-M-12"),
    "U5": ("Texas Instruments", "LM66200DRLR"),
    "U6": ("hongjiacheng", "SRV05-4"),
}
TP = "TestPoint:TestPoint_Pad_D1.0mm"


def testpoint(sheet, ref, x, y, net):
    """Bare 1 mm test pad (no part; probe access for bring-up)."""
    part(sheet, ref, "Connector:TestPoint", x, y, {"1": net}, "TP", TP)


def fields(ref):
    if ref in MPN:
        return {"Manufacturer": MPN[ref][0], "MPN": MPN[ref][1]}
    return {}


P = K.Project("nuts", {"nuts": os.path.join(HERE, "nuts.kicad_sym")})
NETS = {}  # ref -> {pin: net}, for check_sch.py


def part(sheet, ref, lib_id, x, y, nets, value, fp, rot=0, stub=2.54, bus=False):
    NETS[ref] = dict(nets)
    sheet.add(ref, lib_id, x, y, nets, value=value, footprint=fp, rot=rot, fields=fields(ref), stub=stub, bus=bus)


def vert(sheet, ref, kind, x, y, top, bottom, value, fp):
    """Vertical two-pin part: pin 1 at the top."""
    part(sheet, ref, "Device:" + kind, x, y, {"1": top, "2": bottom}, value, fp)


def horiz(sheet, ref, kind, x, y, left, right, value, fp):
    """Horizontal two-pin part: pin 1 on the left."""
    part(sheet, ref, "Device:" + kind, x, y, {"1": left, "2": right}, value, fp, rot=90)


# =============================================================================
# 1. Power
# =============================================================================
pw = P.sheet("Power", "power.kicad_sch", title="Nuts - power")
pw.text("5 V (Flipper or USB-C, OR-ed by U5 on the USB-C sheet) -> 3.3 V buck (U3). TLV62569: Vout = 0.6 V x (1 + R1/R2) = 3.39 V;\n"
        "2.2 uH + 22 uF is TI's recommended combination. 100k / 21.5k / 30 pF gives extra headroom for SFP_3V3 under 3 W 10G modules\n"
        "while keeping TI's scaled feed-forward zero and pole (SLVSDG1C 8.2.2).", 25.4, 22.86)
part(pw, "U3", "Regulator_Switching:TLV62569DBV", 76.2, 76.2,
     {"1": "+5V", "4": "+5V", "2": "GND", "3": "BUCK_SW", "5": "BUCK_FB"}, "TLV62569DBV", None)
vert(pw, "C2", "C_Small", 50.8, 88.9, "+5V", "GND", "10u 25V X5R", C0603)
horiz(pw, "L3", "L_Small", 116.84, 73.66, "BUCK_SW", "+3V3", "2.2u", L2520)
vert(pw, "R1", "R_Small", 139.7, 83.82, "+3V3", "BUCK_FB", "100k 1%", R0402)
vert(pw, "C4", "C_Small", 157.48, 83.82, "+3V3", "BUCK_FB", "30p C0G", C0603)
vert(pw, "R2", "R_Small", 139.7, 109.22, "BUCK_FB", "GND", "21.5k 1%", R0402)
vert(pw, "C3", "C_Small", 175.26, 88.9, "+3V3", "GND", "22u 10V X5R", C0805)
pw.flag("+3V3", 175.26, 55.88)
pw.flag("GND", 200.66, 55.88)

pw.text("SFP module supply switch (U4). TPS2553: current limit 1.2-1.375 A with RILIM 20k (SLVS841G),\n"
        "auto-retry, built-in soft start; FAULT (open drain, R20 pull-up) to PA15. EN must not float: R15 holds it low.", 25.4, 137.16)
part(pw, "U4", "nuts:TPS2553DBV", 88.9, 170.18,
     {"1": "+3V3", "3": "SFP_PWR_EN", "6": "SFP_3V3", "4": "SFP_FAULT", "5": "U4_ILIM", "2": "GND"}, "TPS2553DBV", None)
vert(pw, "C5", "C_Small", 43.18, 185.42, "+3V3", "GND", "1u 25V X5R", C0402)
vert(pw, "R15", "R_Small", 68.58, 195.58, "SFP_PWR_EN", "GND", "100k", R0402)
vert(pw, "R19", "R_Small", 119.38, 190.5, "U4_ILIM", "GND", "20k 1%", R0402)
vert(pw, "R20", "R_Small", 129.54, 160.02, "+3V3", "SFP_FAULT", "10k", R0402)
vert(pw, "C7", "C_Small", 142.24, 185.42, "SFP_3V3", "GND", "22u 10V X5R", C0805)
vert(pw, "C9", "C_Small", 165.1, 185.42, "SFP_3V3", "GND", "100n", C0402)
pw.text("Test pads (bottom side, no part): 5V, 3V3, module supply, GND.", 203.2, 160.02)
testpoint(pw, "TP1", 210.82, 182.88, "+5V")
testpoint(pw, "TP2", 226.06, 182.88, "+3V3")
testpoint(pw, "TP3", 241.3, 182.88, "SFP_3V3")
testpoint(pw, "TP4", 256.54, 182.88, "GND")

# =============================================================================
# 2. Co-processor
# =============================================================================
mc = P.sheet("MCU", "mcu.kicad_sch", title="Nuts - co-processor CH32V307WCU6")
mc.text("Pin functions: WCH datasheet V3.9, table 3-1, QFN68 column (RGMII per alternate-function table;\n"
        "PB12/PB13 = RGMII MDC/MDIO). Crystal 25 MHz -> 96 MHz core via PLL2 (fw/ch32v307/system_nuts.c).\n"
        "PB6/PB7 = USB HS to the USB-C port; PB5 senses USB VBUS; PA6 / PA4 (ADC6 / ADC4) read CC1 / CC2.\n"
        "Module control lines on pins 37-43, in the cage's pin order.", 25.4, 22.86)
u1 = {
    # RGMII to the bridge PHY
    "16": "U1_TXC", "19": "RGMII_TXCTL", "23": "RGMII_TXD0", "24": "RGMII_TXD1", "25": "RGMII_TXD2", "26": "RGMII_TXD3",
    "8": "RGMII_RXC", "9": "RGMII_RXCTL", "10": "RGMII_RXD0", "11": "RGMII_RXD1", "14": "RGMII_RXD2", "15": "RGMII_RXD3",
    "35": "PHY_MDC", "36": "PHY_MDIO", "33": "PHY_NRST",
    # SFP cage control (37-43 follow the cage's low-speed pin order)
    "29": "SFP_SCL", "30": "SFP_SDA", "37": "SFP_TX_FAULT", "38": "SFP_TX_DISABLE", "39": "SFP_MOD_ABS",
    "40": "SFP_RS0", "41": "SFP_RX_LOS", "42": "SFP_RS1", "43": "SFP_PWR_EN", "53": "SFP_FAULT",
    # LEDs, button, host UART, debug
    "64": "RGB_DIN", "44": "MCU_TX", "45": "MCU_RX", "48": "SWDIO", "52": "SWCLK",
    # USB-C
    "61": "USB_DM", "62": "USB_DP", "60": "VBUS_DET", "22": "CC1_ADC", "20": "CC2_ADC",
    # clock, reset, boot
    "5": "MCU_XI", "6": "MCU_XO", "7": "NRST", "63": "BOOT0", "28": "BOOT1",
    # supplies (69 = exposed pad)
    "1": "+3V3", "17": "+3V3", "31": "+3V3", "32": "+3V3", "50": "+3V3", "51": "+3V3", "67": "+3V3", "68": "+3V3",
    "13": "VDDA", "12": "GND", "18": "GND", "49": "GND", "69": "GND",
}
part(mc, "U1", "MCU_WCH_RiscV:CH32V30xWxUx", 165.1, 152.4, u1, "CH32V307WCU6", QFN68)
x = 254.0
for ref in ("C12", "C13", "C14", "C15"):
    vert(mc, ref, "C_Small", x, 43.18, "+3V3", "GND", "100n", C0402)
    x += 10.16
vert(mc, "C17", "C_Small", x, 43.18, "+3V3", "GND", "10u 10V X5R", C0603)
mc.text("C12-C15: one per supply group (17, 31/32, 50/51, 67/68), at the pins.", 254.0, 55.88)
vert(mc, "FB1", "FerriteBead_Small", 271.78, 83.82, "+3V3", "VDDA", "120R@100MHz", FB0603)
vert(mc, "C18", "C_Small", 289.56, 83.82, "VDDA", "GND", "1u", C0402)
vert(mc, "C19", "C_Small", 299.72, 83.82, "VDDA", "GND", "100n", C0402)
mc.flag("VDDA", 312.42, 71.12)
part(mc, "Y1", "Device:Crystal_GND24", 279.4, 116.84, {"1": "MCU_XI", "3": "MCU_XO", "2": "GND", "4": "GND"},
     "25MHz 20pF", XTAL, stub=5.08)
vert(mc, "C22", "C_Small", 261.62, 124.46, "MCU_XI", "GND", "33p C0G", C0402)
vert(mc, "C23", "C_Small", 297.18, 124.46, "MCU_XO", "GND", "33p C0G", C0402)
vert(mc, "R11", "R_Small", 261.62, 152.4, "+3V3", "NRST", "10k", R0402)
vert(mc, "C21", "C_Small", 261.62, 172.72, "NRST", "GND", "100n", C0402)
vert(mc, "R12", "R_Small", 289.56, 165.1, "BOOT0", "GND", "10k", R0402)
vert(mc, "R13", "R_Small", 307.34, 165.1, "BOOT1", "GND", "10k", R0402)
RGB = "LED_SMD:LED_WS2812B-2020_PLCC4_2.0x2.0mm"
RGB_CHAIN = ["RGB_DIN", "RGB_D2", "RGB_D3", "RGB_D4", "RGB_D5", None]
for i in range(5):
    nets = {"3": RGB_CHAIN[i], "4": "+3V3", "2": "GND"}
    if RGB_CHAIN[i + 1]:
        nets["1"] = RGB_CHAIN[i + 1]
    part(mc, f"D{i + 1}", "LED:WS2812B-2020", 261.62 + 17.78 * i, 205.74, nets, "1312020030000", RGB)
for i, ref in enumerate(("C36", "C37", "C46", "C47", "C48")):
    vert(mc, ref, "C_Small", 261.62 + 17.78 * i + 8.89, 228.6, "+3V3", "GND", "100n", C0402)
mc.text("D1-D5: Wurth 1312020030000 (WL-ICLED 2020, LCSC C23582654, Economic PCBA, MSL 3), chained\n"
        "from PB8 [64]; +3V3 (3.3-5.5 V), 100n at each; 800 kbps GRB (WS2812B-compatible).", 254.0, 241.3)
part(mc, "J3", "Connector_Generic:Conn_01x04", 391.16, 205.74,
     {"1": "+3V3", "2": "GND", "3": "SWDIO", "4": "SWCLK"}, "SWD (WCH-LinkE)",
     "nuts:SWD_Pads_1x04_P2.54mm", stub=5.08)
horiz(mc, "R21", "R_Small", 266.7, 238.76, "U1_TXC", "RGMII_TXC", "22", R0603)
mc.text("R21: series resistor at the TX clock source, next to U1 pin 16 (HARDWARE.md 5).\n"
        "0603 so it can be changed by hand.", 254.0, 246.38)

# =============================================================================
# 3. Bridge PHY
# =============================================================================
ph = P.sheet("PHY bridge", "phy.kicad_sch", title="Nuts - RGMII to SGMII bridge YT8531SH")
ph.text("YT8531SH per Motorcomm's datasheet (draft 04). Single 3.3 V supply; its own switching regulator makes the\n"
        "1.1 V core rail through L4 (LX, pin 32). Operating mode (SGMII <-> RGMII bridge, 1000BASE-X) set by firmware\n"
        "(EXT 0xA001); the straps below give PHY address 0, 3.3 V RGMII I/O, UTP <-> RGMII until then.\n"
        "Unused copper (MDI) pins float. Exposed pad = pin 49 = GND.", 25.4, 22.86)
u2 = {
    "21": "RGMII_TXC", "20": "RGMII_TXCTL", "19": "RGMII_TXD0", "18": "RGMII_TXD1", "17": "RGMII_TXD2", "16": "RGMII_TXD3",
    "28": "U2_RXC", "27": "RGMII_RXCTL", "26": "RGMII_RXD0", "25": "RGMII_RXD1", "24": "RGMII_RXD2", "23": "RGMII_RXD3",
    "14": "PHY_MDC", "15": "PHY_MDIO", "13": "PHY_NRST",
    "35": "PHY_LED0", "36": "PHY_LED1",
    "38": "SFP_RD_P", "39": "SFP_RD_N", "40": "SFP_TD_P", "41": "SFP_TD_N",
    "45": "PHY_XTAL1", "46": "PHY_XTAL2", "48": "PHY_RBIAS",
    "1": "+3V3", "12": "+3V3", "30": "+3V3", "29": "+3V3", "31": "+3V3",
    "32": "PHY_LX", "4": "PHY_1V1", "9": "PHY_1V1", "47": "PHY_1V1", "22": "PHY_1V1",
    "43": "GND", "49": "GND",
}
part(ph, "U2", "nuts:YT8531SH", 152.4, 160.02, u2, "YT8531SH-CA", None)
x = 254.0
for ref in ("C26", "C27", "C28", "C29", "C30"):
    vert(ph, ref, "C_Small", x, 48.26, "+3V3", "GND", "100n", C0402)
    x += 10.16
vert(ph, "C35", "C_Small", x, 48.26, "+3V3", "GND", "4.7u", C0603)
vert(ph, "C40", "C_Small", x + 10.16, 48.26, "+3V3", "GND", "10u 10V X5R", C0603)
ph.text("+3V3: one 100n per pin 1, 12 (AVDD33), 30 (DVDD33), 29 (DVDD_RGMII, with 4.7u),\n"
        "31 (VDD33_LX, the regulator's input, with 10u).", 254.0, 60.96)
horiz(ph, "L4", "L_Small", 266.7, 86.36, "PHY_LX", "PHY_1V1", "2.2u", L2520)
ph.flag("PHY_1V1", 289.56, 81.28)
x = 254.0
for ref in ("C31", "C32", "C33", "C34"):
    vert(ph, ref, "C_Small", x, 109.22, "PHY_1V1", "GND", "100n", C0402)
    x += 10.16
vert(ph, "C41", "C_Small", x, 109.22, "PHY_1V1", "GND", "10u 10V X5R", C0603)
ph.text("1.1 V core: L4 right at LX (pin 32), 10u at its output; one 100n per pin 4, 9, 47 (AVDDL)\n"
        "and 22 (DVDDL, inside the RGMII pin row: its cap sits between TX_CLK and RXD3).", 254.0, 124.46)
part(ph, "Y2", "Device:Crystal_GND24", 279.4, 157.48, {"1": "PHY_XTAL2", "3": "PHY_XTAL1", "2": "GND", "4": "GND"},
     "25MHz 20pF", XTAL, stub=5.08)
vert(ph, "C24", "C_Small", 261.62, 165.1, "PHY_XTAL1", "GND", "33p C0G", C0402)
vert(ph, "C25", "C_Small", 297.18, 165.1, "PHY_XTAL2", "GND", "33p C0G", C0402)
ph.text("Pins 45/46 are XTAL_I/XTAL_O or the reverse, by package version: the crystal does not care.", 254.0, 180.34)
vert(ph, "R3", "R_Small", 322.58, 165.1, "PHY_RBIAS", "GND", "2.49k 1%", R0603)
vert(ph, "R4", "R_Small", 261.62, 205.74, "+3V3", "PHY_MDIO", "1.5k", R0402)
vert(ph, "R14", "R_Small", 289.56, 205.74, "PHY_NRST", "GND", "10k", R0402)
x = 312.42
for ref, net in (("R31", "PHY_LED0"), ("R32", "PHY_LED1")):
    vert(ph, ref, "R_Small", x, 205.74, net, "GND", "4.7k", R0402)
    x += 12.7
ph.text("Straps, latched at reset: LED0 low = PHY address 0 (with RX_CLK, RX_CTL's own pull-downs);\n"
        "LED1 low (and LED2, by its own pull-down) = CFG_LDO 00 = RGMII I/O from the 3.3 V at DVDD_RGMII.\n"
        "LED1 pulls up inside the chip: without R32 the I/O would run from its 2.5 V LDO against the 3.3 V rail.", 254.0, 223.52)
horiz(ph, "R22", "R_Small", 271.78, 238.76, "U2_RXC", "RGMII_RXC", "22", R0603)
ph.text("R22: series resistor at the RX clock source, next to U2 pin 28.", 254.0, 248.92)
ph.text("Test pads (bottom side): 1V1, RESETn, MDC, MDIO, GND.", 25.4, 254.0)
for ref, net in (("TP5", "PHY_1V1"), ("TP8", "PHY_NRST"), ("TP9", "PHY_MDC"), ("TP10", "PHY_MDIO"), ("TP11", "GND")):
    testpoint(ph, ref, 30.48 + 20.32 * int(ref[2:]) - 20.32 * 5, 271.78, net)
ph.text("Ground pads beside U1, U2 and the 1V1 pad, for a scope's short ground spring.", 25.4, 287.02)
for i in range(3):
    testpoint(ph, f"TP{14 + i}", 30.48 + 20.32 * i, 297.18, "GND")

# =============================================================================
# 4. SFP+ port
# =============================================================================
sf = P.sheet("SFP port", "sfp.kicad_sch", title="Nuts - SFP+ cage")
sf.text("TE 1888247-1 connector + 2007194-1 cage (one footprint, hardware/kicad/nuts.pretty).\n"
        "Supply filter per INF-8074i figure 2A: 1 uH per rail; 100n + 10u at VccT and at VccR;\n"
        "supply side 100n + 22u (power sheet). SH = cage, chassis ground via 1M || 1n.", 25.4, 22.86)
j1 = {"1": "GND", "2": "SFP_TX_FAULT", "3": "SFP_TX_DISABLE", "4": "SFP_SDA", "5": "SFP_SCL", "6": "SFP_MOD_ABS",
      "7": "SFP_RS0", "8": "SFP_RX_LOS", "9": "SFP_RS1", "10": "GND", "11": "GND", "12": "SFP_RD_N", "13": "SFP_RD_P",
      "14": "GND", "15": "SFP_VCCR", "16": "SFP_VCCT", "17": "GND", "18": "SFP_TD_P", "19": "SFP_TD_N", "20": "GND",
      "SH": "CHASSIS"}
part(sf, "J1", "nuts:SFP_Host", 139.7, 116.84, j1, "SFP+ host", "nuts:SFP_TE_1888247-1_2007194-1", bus=True)
horiz(sf, "L1", "L_Small", 228.6, 63.5, "SFP_3V3", "SFP_VCCT", "1u", L2520)
vert(sf, "C10", "C_Small", 251.46, 71.12, "SFP_VCCT", "GND", "100n", C0402)
vert(sf, "C38", "C_Small", 264.16, 71.12, "SFP_VCCT", "GND", "10u 10V X5R", C0603)
horiz(sf, "L2", "L_Small", 228.6, 96.52, "SFP_3V3", "SFP_VCCR", "1u", L2520)
vert(sf, "C11", "C_Small", 251.46, 104.14, "SFP_VCCR", "GND", "100n", C0402)
vert(sf, "C8", "C_Small", 264.16, 104.14, "SFP_VCCR", "GND", "10u 10V X5R", C0603)
sf.flag("SFP_VCCT", 284.48, 55.88)
sf.flag("SFP_VCCR", 284.48, 88.9)
x = 66.04
for ref, net, pull in (("R5", "SFP_SCL", "SFP_3V3"), ("R6", "SFP_SDA", "SFP_3V3"), ("R7", "SFP_TX_DISABLE", "SFP_3V3"),
                       ("R8", "SFP_MOD_ABS", "+3V3"), ("R9", "SFP_RX_LOS", "SFP_3V3"), ("R10", "SFP_TX_FAULT", "SFP_3V3")):
    vert(sf, ref, "R_Small", x, 182.88, pull, net, "4.7k", R0402)
    x += 20.32
sf.text("Pull-ups to the module supply, so nothing feeds an unpowered module through its ESD diodes;\n"
        "MOD_ABS to 3V3 (the module grounds it, and insertion must be seen with the module off).", 66.04, 205.74)
testpoint(sf, "TP12", 66.04, 228.6, "SFP_SDA")
testpoint(sf, "TP13", 86.36, 228.6, "SFP_SCL")
vert(sf, "R16", "R_Small", 233.68, 167.64, "CHASSIS", "GND", "1M", R0402)
vert(sf, "C43", "C_Small", 251.46, 167.64, "CHASSIS", "GND", "1n 50V", C0402)

# =============================================================================
# 5. Flipper GPIO header
# =============================================================================
fz = P.sheet("Flipper header", "flipper.kicad_sch", paper="A4", title="Nuts - Flipper Zero GPIO")
fz.text("Flipper Zero GPIO, single row: pins 1-8 + 9-18, right-angle headers\n"
        "(Flipper drawing External module (B9)). 5 V switched by the app; FZ_5V meets USB VBUS in U5.", 25.4, 22.86)
j2 = {"1": "FZ_5V", "6": "BOOT0", "7": "NRST", "8": "GND", "11": "GND", "18": "GND", "13": "FZ_TX", "14": "FZ_RX"}
part(fz, "J2", "Connector_Generic:Conn_01x18", 101.6, 99.06, j2, "Flipper GPIO", "nuts:FlipperZero_GPIO_RightAngle", bus=True)
horiz(fz, "R18", "R_Small", 160.02, 76.2, "FZ_TX", "MCU_RX", "1k", R0402)
horiz(fz, "R17", "R_Small", 160.02, 93.98, "MCU_TX", "FZ_RX", "1k", R0402)
vert(fz, "C1", "C_Small", 160.02, 124.46, "FZ_5V", "GND", "1u 25V X5R", C0402)
fz.flag("FZ_5V", 177.8, 114.3)
fz.text("Pin 13 = Flipper TX -> MCU RX (PA10); pin 14 = Flipper RX <- MCU TX (PA9).", 139.7, 63.5)


# =============================================================================
# 6. USB-C: power OR-ing and USB data
# =============================================================================
us = P.sheet("USB-C", "usb.kicad_sch", paper="A4", title="Nuts - USB-C power and data")
us.text("USB-C receptacle (sink, USB 2.0): 5.1k on CC1/CC2 asks a source for 5 V default current.\n"
        "U5 LM66200 passes the higher of USB VBUS and the Flipper's 5 V (FZ_5V) to +5V and blocks\n"
        "reverse current, so a power bank never back-feeds the Flipper; it soft-starts +5V (1.7 ms).\n"
        "U6 SRV05-4: ESD on D+ (I/O1) and D- (I/O2), one channel each, and VBUS. VBUS_DET (PB5) tells the firmware USB is present.", 25.4, 22.86)
j4 = {"A1": "GND", "A12": "GND", "B1": "GND", "B12": "GND", "SH": "GND",
      "A4": "VBUS", "A9": "VBUS", "B4": "VBUS", "B9": "VBUS",
      "A5": "USB_CC1", "B5": "USB_CC2", "A6": "USB_DP", "B6": "USB_DP", "A7": "USB_DM", "B7": "USB_DM"}
part(us, "J4", "Connector:USB_C_Receptacle_USB2.0_16P", 55.88, 109.22, j4, "USB-C",
     "nuts:USB_C_Receptacle_HRO_TYPE-C-31-M-12")
vert(us, "R24", "R_Small", 101.6, 142.24, "USB_CC1", "GND", "5.1k 1%", R0402)
vert(us, "R25", "R_Small", 114.3, 142.24, "USB_CC2", "GND", "5.1k 1%", R0402)
part(us, "U6", "Power_Protection:SRV05-4", 139.7, 109.22,
     {"1": "USB_DP", "3": "USB_DM", "5": "VBUS", "2": "GND"}, "SRV05-4",
     "Package_TO_SOT_SMD:SOT-23-6")
part(us, "U5", "nuts:LM66200DRL", 160.02, 160.02,
     {"3": "VBUS", "6": "FZ_5V", "4": "GND", "2": "+5V", "7": "+5V", "1": "GND", "5": "GND"}, "LM66200",
     "Package_TO_SOT_SMD:SOT-583-8")
vert(us, "C44", "C_Small", 119.38, 172.72, "VBUS", "GND", "4.7u 10V X5R", C0603)
vert(us, "R26", "R_Small", 213.36, 101.6, "VBUS", "VBUS_DET", "10k", R0402)
vert(us, "R27", "R_Small", 213.36, 124.46, "VBUS_DET", "GND", "20k", R0402)
us.flag("VBUS", 76.2, 76.2)
horiz(us, "R29", "R_Small", 170.18, 50.8, "USB_CC1", "CC1_ADC", "1k", R0402)
horiz(us, "R30", "R_Small", 170.18, 63.5, "USB_CC2", "CC2_ADC", "1k", R0402)
us.text("R29/R30: CC1/CC2 to ADC (PA6/PA4) through 1k, so the firmware\n"
        "can read what current the USB source offers (0.5, 1.5 or 3 A).", 152.4, 76.2)


def write():
    P.write(HERE, "Nuts - Ethernet tester for Flipper Zero", REV, DATE)
    pro = {"meta": {"filename": "nuts.kicad_pro", "version": 1},
           "erc": {"rule_severities": {}},
           "schematic": {"page_layout_descr_file": "", "legacy_lib_dir": "", "legacy_lib_list": []},
           "sheets": [[P.root_uuid, "Root"]] + [[s.uuid, s.name] for s in P.sheets],
           "boards": [], "text_variables": {}}
    # keep what the board generator and KiCad store in the project (rules, net classes)
    path = os.path.join(HERE, "nuts.kicad_pro")
    if os.path.exists(path):
        old = json.load(open(path))
        old.update({k: v for k, v in pro.items() if k in ("meta", "sheets")})
        old.setdefault("erc", pro["erc"])
        pro = old
    with open(path, "w") as fh:
        json.dump(pro, fh, indent=2)
    with open(os.path.join(HERE, "sym-lib-table"), "w") as fh:
        fh.write('(sym_lib_table\n  (version 7)\n  (lib (name "nuts")(type "KiCad")(uri "${KIPRJMOD}/nuts.kicad_sym")(options "")(descr "Nuts project symbols"))\n)\n')
    with open(os.path.join(HERE, "fp-lib-table"), "w") as fh:
        fh.write('(fp_lib_table\n  (version 7)\n  (lib (name "nuts")(type "KiCad")(uri "${KIPRJMOD}/nuts.pretty")(options "")(descr "Nuts project footprints"))\n)\n')
    with open(os.path.join(HERE, "nets.json"), "w") as fh:
        json.dump(NETS, fh, indent=1, sort_keys=True)


if __name__ == "__main__":
    write()
    print(f"wrote {len(P.sheets)} sheets, {len(NETS)} parts")
