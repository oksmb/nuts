# Nuts board — hardware definition, revision C

This defines the circuit for the Nuts PCB: parts, every connection by signal,
layout rules and bring-up. The schematic in `hardware/kicad/` is generated
from it and checked against it (§4.6). Read [DESIGN.md](DESIGN.md) for the
reasoning.

Sources of truth, so nothing here has to be taken on faith:

- MCU pin assignment: `fw/ch32v307/board.h` (keep in sync with this file).
- CH32V307 RGMII signal per pin: WCH datasheet *CH32V303/305/307/317*
  V3.9 (CH32V307DS0.PDF from wch-ic.com, SHA-256 9747c52e34d1f48c…),
  alternate-function table, cross-checked against the reference
  manual *CH32FV2x_V3xRM* table 27-1 and WCH's example driver
  `EVT/EXAM/ETH/MAC_RAW/ETH_Driver/eth_driver_RGMII.c`
  (github.com/openwch/ch32v307), which configures the same pins as
  outputs and inputs.
- CH32V307WCU6 QFN-68 pin numbers: the datasheet's table 3-1, QFN68
  column, which agrees with KiCad's stock `CH32V30xWxUx` symbol for every
  pin used (`check_sch.py` compares §4.2 with the symbol).
- SFP cage pinout: SFP MSA (INF-8074i / SFF-8431).
- YT8531SH pinout, supplies, straps and register behaviour:
  Motorcomm's datasheet *YT8531SH / YT8531SC* (pin list, chapter 6
  registers), cross-checked against Linux's `drivers/net/phy/motorcomm.c`
  for the RGMII delay steps. The pin numbers in §4.3 are transcribed from
  its pin list.
- 88E1111 (inside the 1G module): Marvell datasheet MV-S100649-00 rev. M.

## 1. Block diagram

```
 Flipper header                                                       SFP+ cage
 ┌──────────┐ 5V   ┌────────┐ 3V3 ┌───────────────┐                 ┌──────────┐
 │ 1  +5V   ├─────►│ buck   ├──┬─►│ CH32V307WCU6  │                 │          │
 │ 13 TX    ├─────►│ 3.3V 2A│  │  │               │ RGMII (12)      │          │
 │ 14 RX    │◄─────┴────────┘  │  │  gigabit MAC  ├──────┐          │          │
 │ 6  PB2   ├─ BOOT0           │  │               │◄─────┤ 125 MHz  │          │
 │ 7  PC3   ├─ NRST            │  │  PB12/13 MDIO ├────┐ │          │          │
 │ GND      │                  │  │  PB10/11 I²C  ├──┐ │ ▼          │          │
 └──────────┘                  │  │  37..43  ctrl ├┐ │ │ ┌────────┐ │          │
                               │  └───────────────┘│ │ └►│YT8531S │ │          │
                               │                   │ │   │ bridge ├─┤ TD± RD±  │
                               ├──────────────────────── │        │ │ (SGMII)  │
                               │   ┌─────────────┐ │ │   └────────┘ │          │
                               └──►│ load switch ├─┼─┼─────────────►│ VccT/R   │
                                   └─────────────┘ │ └─────────────►│ SDA SCL  │
                                         ▲ PA8     └───────────────►│ TX_DIS.. │
                                                                    └──────────┘
```

## 2. Bill of materials

The full list with every passive is in [`bom.csv`](bom.csv) (108 references: 92 assembled top-side SMT parts, 14 bare test pads, `J2` THT Flipper header, `J3` bare SWD pads, plus hand-soldered cage `J1b`). The parts that matter, and why each was chosen:

| Ref | Part | Package | Why this part | Checked against |
|---|---|---|---|---|
| U1 | WCH **CH32V307WCU6** | QFN-68 8 × 8 mm, 0.4 mm | Gigabit MAC; small enough for the horizontal layout. LCSC C5142795, low stock: buy early | WCH datasheet V3.9 |
| U2 | Motorcomm **YT8531SH-CA** | QFN-48 6 × 6 mm, 0.4 mm | RGMII ↔ SGMII/1000BASE-X bridge; runs from 3.3 V alone (its own 1.1 V switcher, L4); its RGMII pins face the MCU's in the same order, so RGMII needs no crossings or vias. LCSC C20415433 | Motorcomm datasheet |
| J1a | TE **1888247-1** | SMT | 20-position SFP/SFP+ connector, 30 µin gold | TE SFP+ quick reference guide; TE product datasheet |
| J1b | TE **2007194-1** | Through-hole solder tail | Single-port SFP+ cage ("PCI solder tail"), listed with J1a in TE's SFP+ family; solder tail rather than press-fit so it can be fitted without a press | TE SFP+ quick reference guide; TE application spec 114-13120 rev L |
| U3 | TI **TLV62569DBVR** | SOT-23-5 | 2.5–5.5 V in (6 V absolute), 2 A buck at 1.5 MHz | TI datasheet SLVSDG1C |
| L3 | Murata **DFE252012P-2R2M=P2** | 2520 | 2.2 µH for U3 (TI's recommended value): 2.2 A, 70 mΩ. TI's sizing rule (peak current + 20–30 %) gives 1.8 A at this board's load; the regulator's full 2 A would need the F series (2.3 A), which LCSC does not stock | LCSC C391305; sizing per TI SLVSDG1C §8.2.2.4 |
| U4 | TI **TPS2553DBVR** | SOT-23-6 | Module supply switch, current-limited: 1.2–1.375 A set by R19 (20 kΩ), 85 mΩ, built-in soft start, auto-retry, FAULT output; EN active high from a 3.3 V GPIO. A shorted or faulty module can't pull the board's 3.3 V down. LCSC C55266 | TI datasheet SLVS841G |
| L1, L2 | Murata **DFE252012F-1R0M=P2** | 2520 | 1 µH SFP supply filters (one per rail, per INF-8074i figure 2A): 3.3 A, 40 mΩ (the MSA asks for under 1 Ω), so a 3 W module loses under 40 mV | LCSC C435392; value per INF-8074i |
| Y1, Y2 | SJK **7U25000E20UCG** | 3225 | Both crystals, one part: 25 MHz, ±10 ppm (±30 ppm over temperature), 20 pF load, **ESR ≤ 40 Ω** (the bridge allows 50 Ω, the co-processor 80 Ω), C0 ≤ 3 pF | SJK specification rev A1; Motorcomm table 138; WCH table 4-12; LCSC C251615 |
| FB1 | Murata **BLM18PG121SN1D** | 0603 | VDDA filter: 120 Ω at 100 MHz, 2 A; a JLC basic part | Distributor listings |
| D1–D5 | Würth Elektronik **1312020030000** (WL-ICLED) | 2.0 × 2.0 mm | Five addressable RGB LEDs chained from one data line (PB8): status, link, and three extra indicators. Rated 3.3–5.5 V, run from `+3V3` with one 100 nF 0402 cap per LED (`C36, C37, C46, C47, C48`); 800 kbps GRB WS2812B-compatible protocol, 5 kHz PWM, 4 kV ESD, MSL 3, **Economic PCBA** eligible (Worldsemi WS2812B-2020-V6 `C52917434` is flagged Standard-only / high assembly difficulty by JLC). Shares the same clockwise pinout (`VDD → DIN → GND → DOUT`) on the board's 2020 pads with CPL rotation set to `90°` (`fab.py`). LCSC C23582654 | Würth Elektronik 1312020030000 datasheet |
| J2 | 2.54 mm **right-angle** male headers, 1×8 + 1×10 | THT, 1.0 mm holes | Flipper GPIO (see §4.1 for geometry) | Flipper drawing "External module (B9)" |
| J3 | SWD pads 1×4, 2.54 mm | bare copper, bottom | Debug: 3V3, GND, SWDIO, SWCLK (WCH-LinkE, pogo pins or soldered wires; it needs no reset line, and NRST stays on Flipper pin 7). Leave the debugger's 3V3 unconnected while the Flipper or USB powers the board | — |
| J4 | HRO **TYPE-C-31-M-12** | SMT + shell tabs | USB-C receptacle (USB 2.0 sink): power from a power bank or charger, and USB data to U1. Paste over the four shell legs (pin-in-paste), so reflow solders them | — |
| U5 | TI **LM66200DRLR** | SOT-583 (DRL) | Dual ideal diode: the higher of USB VBUS and the Flipper's 5 V feeds the board; blocks back-feed; 40 mΩ, 2.5 A per channel; soft-starts its output | TI datasheet SLVSG04 |
| U6 | hongjiacheng **SRV05-4** | SOT-23-6 | ESD protection for D+/D− and VBUS: one channel per line (D+ on I/O1, pin 1; D− on I/O2, pin 3; pins 4 and 6 open; VBUS on 5), about 1 pF per USB line; a JLC preferred part, LCSC C7420376 (not the SRV05-4-P-T7, whose 3.5 pF per channel makes 7 pF per line, too much for High-Speed USB) | SRV05-4 pin-out as in KiCad's symbol (onsemi), shared by the second sources |

**One crystal part, used twice.** Both chips run from 25 MHz, and Y1 and
Y2 are the same part: SJK 7U25000E20UCG (LCSC C251615), with a 20 pF load,
ESR ≤ 40 Ω and C0 ≤ 3 pF.

- **Bridge (Y2):** Motorcomm's datasheet (table 138) asks for 25 MHz
  ±50 ppm, ESR ≤ 50 Ω and drive level ≤ 0.5 mW, and gives no load
  capacitance. The frequency budget is ±10 ppm at 25 °C, ±30 ppm from −40
  to 85 °C and ±3 ppm a year of aging: ±43 ppm. At 20 pF the crystal is
  pulled about a third as much per pF of stray-capacitance error as at
  12 pF. That matters here, because this clock sets the Ethernet frequency.
- **Co-processor (Y1):** WCH's datasheet (table 4-12) recommends ESR
  ≤ 80 Ω, and its reference crystal is 20 pF at 60 Ω, so this one is inside
  WCH's own operating point. Small 8 MHz crystals sit at or above 80 Ω,
  which is why it runs from 25 MHz too. Its clock tree reaches the same
  96 MHz as before (25 ÷ 5 × 8 ÷ 5 × 12), set up in
  `fw/ch32v307/system_nuts.c`.
- **Oscillator margin on the co-processor:** the transconductance a crystal
  needs is 4 × ESR × (2πf)² × (C0 + CL)², 2.1 mA/V here, against the
  oscillator's 17 mA/V: a gain margin of 8 (5 is the usual minimum; WCH's
  reference crystal works out at 5.4). WCH gives only a typical figure, so
  the margin is against that. The firmware waits about 65–100 ms for the
  crystal to start before falling back to the internal oscillator; WCH
  gives at most 4 ms.

All four load capacitors (`C22–C25`, 0402) are 33 pF C0G, sized as
2 × (CL − about 4 pF of stray capacitance). Adjust them at bring-up if the
frequency is off.

Board total around **USD 30–40** in single quantities, plus modules (see
DESIGN.md §4). Prices move; the main cost items are the cage and connector
(about $8 together), U2 (about $5) and U1 (about $4).

## 3. Power

```
Flipper pin 1 (FZ_5V) ─ 1 µF ──┐
                               ├─ U5 LM66200 ─► +5V ─ 10 µF ─► U3 TLV62569 ─ L3 2.2 µH ─► 3V3 ─┬─ 22 µF
USB-C VBUS ─ 4.7 µF ─ U6 ESD ──┘  (higher input    (EN tied to VIN)  FB: 100k/21.5k + 30 pF       ├─► U1, U2, pull-ups
                                   wins; no back-feed)                                             └─► U4 TPS2553 ──► SFP_3V3 ─┬─ 22 µF + 100 nF
                                                                     EN = PA8, limit 1.2 A (R19), FAULT → PA15             ├─ L1 1 µH ─► VccT (10 µF + 100 nF at pin)
                                                                                                                             └─ L2 1 µH ─► VccR (10 µF + 100 nF at pin)
```

- **U5** (LM66200) passes whichever of the Flipper's 5 V and USB VBUS is
  higher, and blocks current flowing back into either source, so a power
  bank never feeds the Flipper. It soft-starts the board's +5V over
  1.7 ms (datasheet SLVSG04), which keeps the Flipper's 5 V boost
  converter from seeing the board's input capacitors as a step load. The
  Flipper app says hello before switching its 5 V output on; if a
  USB-powered board answers, it leaves its 5 V off and saves the Flipper's
  battery. The board does **not** charge the Flipper: the Flipper's 5 V
  pin cannot safely take power while its own 5 V output may be on.
- **U3** output: 0.6 V × (1 + 100 k/21.5 k) = 3.39 V (safely inside MCU/PHY
  3.6 V max and SFP MSA 3.465 V max, while keeping VccT/VccR ≥ 3.17 V even
  at hot worst-case 0.9 A drop across `U4` and `L1`/`L2`). TI's network
  (R1 453 kΩ, R2 100 kΩ, 6.8 pF feed-forward across R1) is scaled down by
  4.53 with `C4` = 30 pF across `R1` to preserve the same feed-forward
  zero and pole.
- **Budget at 3.3 V:** module up to 0.9 A (3 W), U2 up to 0.18 A, U1 about
  0.05 A, so about 1.15 A. From the Flipper's 5 V pin (or USB) that is
  about 0.85 A at 90 % efficiency, inside the Flipper's 1.2 A limit. On
  the Flipper's battery that is roughly 1.5 hours with a 10G module; on
  USB power, unlimited.
- **U4** (TPS2553) limits the module's current to 1.2–1.375 A over
  temperature with R19 = 20 kΩ (datasheet table 6.5): above a 3 W 10G
  module's 0.9 A, below what the buck and the Flipper's 5 V can give. On a
  short or an overload it holds the current there, then shuts off and
  retries (auto-retry version), and pulls FAULT low; R20 pulls FAULT up and
  PA15 reads it. Its built-in soft start (turn-on about 3 ms) charges the
  42 µF of host-side SFP rail capacitance with a few tens of mA, plus
  whatever the module itself holds. EN must not float: R15 holds it low
  while the MCU is in reset.
- **A 10G module's start can dip the 3.3 V rail** (measured by the MCU against its
  internal reference; AQR113C module; board on a PC's USB-C port **and** on a
  Flipper that was on the same PC's USB): to about 1.9 V for around
  1 ms, once a second, 3 to 11 times, then steady at 3.32-3.37 V. The MCU rides
  through; the bridge PHY resets. The firmware therefore calibrates RGMII before
  it powers the module, and sets the bridge up again when it finds it reset.
  Crosstalk and Noise set it off as well. With the Flipper taken away and the board
  alone on the same port there was no dip in 7 module starts, and both tests work;
  the same goes for the board fed only by the Flipper's pin 1 with the Flipper on
  USB. So it takes both feeds at once: use one USB cable. (A Flipper on USB always
  has 5 V on pin 1, app or no app: the board is then on as well.)
- **SFP filters** follow INF-8074i figure 2A in topology: 100 nF + 10 µF on
  the supply side, one 1 µH inductor per rail, 100 nF + 10 µF at the VccR
  pin. Two changes for multi-gig copper modules, which draw about three
  times the 300 mA the 2000-era SFP MSA allows for and power their main chip
  from both rails: the supply-side 10 µF is raised to 22 µF, and VccT gets
  the same 10 µF (C38) as VccR instead of 100 nF alone.
- **U2 runs from 3.3 V alone** (Rev C): 3.3 V to `AVDD33`, `DVDD33`,
  `DVDD_RGMII` and the switcher input `VDD33_LX` (10 µF C40 + 100 nF at
  pin 31); the chip's own buck makes the 1.1 V core rail through L4
  (2.2 µH at `LX`, 10 µF at its output), which reaches the `AVDDL` /
  `DVDDL` pins through a 1.1 V island in In2 under the chip, 100 nF at each
  (datasheet limits 1.045–1.32 V; noise under 50 mV on AVDDL, 80 mV on
  DVDDL). Current from 3.3 V in this board's mode (SGMII to RGMII, datasheet
  table 145): about 52 mA with gigabit traffic; the datasheet's worst case
  (copper to RGMII, fast corner, 85 °C, table 148) is 161 mA. Rev A/B's
  88E1512 used its internal 1.8 V and 1.0 V regulators, with no local
  planes for them; its core rail measured at the bottom of its range (§8).
- **RGB LEDs** D1–D5 run from `+3V3`, inside the datasheet's 3.3–5.3 V range
  (blue/green headroom only matters near full brightness). Each LED has a
  dedicated 100 nF 0402 decoupling cap directly underneath (`C36, C37, C46,
  C47, C48`), matching the datasheet application circuit. At a
  brightness of 48/255 (the firmware's default is 16), one colour draws about 2.3 mA and all five LEDs
  at white draw about 35 mA from the 3.3 V buck; dark they draw ≤ 1 µA each.
- Flipper pin 9 (3V3) is not used.

## 4. Connections

### 4.1 Flipper header (J2)

**Geometry** (Flipper drawing "External module (B9)", 14.09.2021, from
docs.flipper.net *External modules blueprints*): a single row of 18 holes,
Ø0.9 mm (1.0 mm on the board: the usual hole for 0.64 mm square pins,
0.9 mm across their corners, with room for the fab's tolerance), 2.54 mm
pitch, in two groups. Pins 1–8 span 17.78 mm, then a
17.78 mm gap from pin 8 to pin 9, then pins 9–18 span 22.86 mm. The headers
are **right-angle**: the module board stands edge-on in the plane of the
Flipper, with a notch in the board edge between the two header groups. A
community KiCad footprint (lomalkin) has the same pin positions.

Flipper's page links the drawing, outline (DXF) and 3D models, but the
links expired in 2023, so only the drawing's preview image was readable.
It gives every dimension needed for the pins.

| Flipper pin | Name | Board net | Notes |
|---|---|---|---|
| 1 | +5V | FZ_5V | switched by the app; joins USB VBUS in U5 |
| 6 | PB2 | BOOT0 | 10 kΩ pull-down on the board; high selects the MCU's boot loader (reserved for in-system update) |
| 7 | PC3 | NRST | open drain from the Flipper; 10 kΩ pull-up + 100 nF on the board |
| 13 | TX | U1 PA10 (USART1 RX) | 1 kΩ series (limits current into an unpowered pin) |
| 14 | RX | U1 PA9 (USART1 TX) | 1 kΩ series |
| 8, 11, 18 | GND | GND | |

### 4.2 MCU (U1, CH32V307WCU6, QFN-68)

QFN-68 (8 × 8 mm, 0.4 mm pitch, exposed pad to GND) for the horizontal
layout; pin numbers from WCH datasheet V3.9, table 3-1, QFN68 column, and
KiCad's stock `CH32V30xWxUx` symbol (they agree). The land pattern is
KiCad's `QFN-68-1EP_8x8mm_P0.4mm_EP5.2x5.2mm`: WCH draws the exposed pad
5.6 mm (+0.6/−0.3), and the 5.2 mm land keeps clear of the signal pins.

**RGMII to the bridge PHY.** Pin functions are fixed by the MCU (no
remapping); short, direct traces, see §5.

| U1 pin | Port | RGMII signal | Dir. (from U1) | U2 pin | U2 name |
|---|---|---|---|---|---|
| 16 | PA2 | GTXC (TX clock) | out | 21 | TX_CLK |
| 19 | PA3 | TXEN (TX control) | out | 20 | TX_CTL |
| 23 | PA7 | TXD0 | out | 19 | TXD0 |
| 24 | PC4 | TXD1 | out | 18 | TXD1 |
| 25 | PC5 | TXD2 | out | 17 | TXD2 |
| 26 | PB0 | TXD3 | out | 16 | TXD3 |
| 8 | PC0 | RXC (RX clock) | in | 28 | RX_CLK/PHYAD1 |
| 9 | PC1 | RXCTL (RX control) | in | 27 | RX_CTL/PHYAD2 |
| 10 | PC2 | RXD0 | in | 26 | RXD0/RXDLY |
| 11 | PC3 | RXD1 | in | 25 | RXD1/CFG_MODE0 |
| 14 | PA0 | RXD2 | in | 24 | RXD2/CFG_MODE1 |
| 15 | PA1 | RXD3 | in | 23 | RXD3/CFG_MODE2 |
| 35 | PB12 | MDC | out | 14 | MDC |
| 36 | PB13 | MDIO | in/out | 15 | MDIO (1.5 kΩ pull-up to 3V3) |

The two RGMII clocks pass through a 22 Ω series resistor placed at their
source: R21 (TXC, at U1 pin 16) and R22 (RXC, at U2 pin 28). Fit 0 Ω instead
if bring-up shows clean edges. There is no 125 MHz clock line from the
bridge (Rev A/B had one, CLK125 to PB1, with R23): the MAC runs from the
MCU's own PLL, and PB1 is unconnected.

PB12/PB13 are the MAC's dedicated management pins in RGMII mode. The
firmware currently drives them in software; the MAC's own management
block can take them over later without a board change.

**Everything else.** The module control lines sit on pins 37–43 in the
order of the cage's low-speed pins (TX_FAULT, TX_DISABLE, MOD_ABS, RS0,
RX_LOS, RS1), so they fan out without crossing.

| U1 pin | Port | Net | Notes |
|---|---|---|---|
| 29 | PB10 | SFP_SCL | open drain, 4.7 kΩ pull-up to SFP_3V3 (also the MCU's hardware I²C2 SCL) |
| 30 | PB11 | SFP_SDA | open drain, 4.7 kΩ pull-up to SFP_3V3 (I²C2 SDA) |
| 37 | PB14 | SFP_TX_FAULT | 4.7 kΩ pull-up to SFP_3V3 |
| 38 | PB15 | SFP_TX_DISABLE | 4.7 kΩ pull-up to SFP_3V3 (MSA) |
| 39 | PC6 | SFP_MOD_ABS | 4.7 kΩ pull-up to 3V3; low = module present |
| 40 | PC7 | SFP_RS0 | driven low while the module is on (reduced rate: the serial link runs at 1.25 GBd; console `rs` sets it) |
| 41 | PC8 | SFP_RX_LOS | 4.7 kΩ pull-up to SFP_3V3 |
| 42 | PC9 | SFP_RS1 | as RS0 |
| 43 | PA8 | SFP_PWR_EN | to U4 enable, 100 kΩ pull-down (module off during reset) |
| 53 | PA15 | SFP_FAULT | from U4's FAULT (open drain, low on overcurrent), 10 kΩ pull-up R20 |
| 33 | PD8 | PHY_NRST to U2 pin 13 | 10 kΩ pull-down (PHY held in reset until the MCU runs) |
| 64 | PB8 | RGB_DIN | data to the five addressable RGB LEDs D1–D5 (Rev C; status, link, and extra indicators). Rev A/B: PE0 [66] and PB9 [65] drove two single-colour LEDs |
| 44 | PA9 | UART TX to Flipper pin 14 | see 4.1 |
| 45 | PA10 | UART RX from Flipper pin 13 | see 4.1 |
| 48 | PA13 | SWDIO | to J3 |
| 52 | PA14 | SWCLK | to J3 |
| 5, 6 | OSC_IN, OSC_OUT | Y1 25 MHz | 33 pF C0G to GND on each side |
| 7 | NRST | from Flipper pin 7 | 10 kΩ pull-up + 100 nF |
| 63 | BOOT0 | from Flipper pin 6 | 10 kΩ pull-down |
| 28 | PB2/BOOT1 | GND through 10 kΩ | |
| 61, 62 | PB6, PB7 | USB_DM, USB_DP | USB HS to J4 through U6. WCH's evaluation-board guide lists these pins (and PA11/PA12) for the boot loader's USB download |
| 60 | PB5 | VBUS_DET | USB VBUS through 10 kΩ / 20 kΩ: high when USB power is present (Self Test shows the source) |
| 22, 20 | PA6, PA4 | CC1_ADC, CC2_ADC | USB-C CC1/CC2 through 1 kΩ (ADC6/ADC4; a pin apart, so both escape inwards through vias and run under U1 to the USB side without crossing): the source's current offer, see 4.7 |
| 32, 50, 68 | VDD | 3V3 | 100 nF per supply group (C12–C15), plus 10 µF |
| 17, 31, 51, 67 | VIO | 3V3 | supply of most I/O pins; must not exceed VDD |
| 13 | VDDA | 3V3 through a ferrite bead | datasheet: VDDA must equal VIO; 1 µF + 100 nF. VREF+ is VDDA inside this package |
| 12 | VSSA | GND | |
| 1 | VBAT | 3V3 | no backup battery; joined to VDD 68 / VIO 67 at the corner, decoupled by C15 (Rev C drops C20) |
| 18, 49, 69 | VSS | GND | 69 = exposed pad |

All other pins: leave unconnected (they default to inputs).

**No module pin is driven while the module is unpowered.** Every pull-up
on a module signal goes to `SFP_3V3`, except MOD_ABS (to 3V3: insertion
must be visible with the module off, and the module grounds it). The
firmware keeps TX_DISABLE, RS0 and RS1 low and the I²C pins released
until it has switched the module on; otherwise these levels would feed
the module's rail through its ESD diodes.

### 4.3 Bridge PHY (U2, YT8531SH-CA, QFN-48)

Motorcomm YT8531SH/YT8531SC datasheet, draft 04 (2021-12-28), figure 2 and
table 1. In order round the package (counter-clockwise) its RGMII pins run
TXD3..TXD0, TX_CTL, TX_CLK, RXD3..RXD0, RX_CTL, RX_CLK: the reverse of the
CH32V307's, so facing each other the two connect without a crossing (§5.1).

| U2 pin | Name | Connects to |
|---|---|---|
| 19, 18, 17, 16 | TXD0, TXD1, TXD2, TXD3 | U1 RGMII transmit data |
| 20 | TX_CTL | U1 RGMII transmit control |
| 21 | TX_CLK | U1 RGMII transmit clock (through R21 at U1) |
| 26, 25, 24, 23 | RXD0/RXDLY, RXD1/CFG_MODE0, RXD2/CFG_MODE1, RXD3/CFG_MODE2 | U1 RGMII receive data. Straps left to the chip's own pulls: RX clock delay on, mode UTP to RGMII until the firmware sets the bridge mode |
| 27 | RX_CTL/PHYAD2 | U1 RGMII receive control |
| 28 | RX_CLK/PHYAD1 | U1 RGMII receive clock, through R22 22 Ω at U2 |
| 14 | MDC | U1 PB12 |
| 15 | MDIO | U1 PB13, pull-up 1.5 kΩ to 3V3 |
| 13 | RESET | U1 PD8, 10 kΩ pull-down (held in reset until the MCU runs; ≥ 10 ms low after power) |
| 35 | LED0/PHYAD0 | 4.7 kΩ to GND: PHY address 0 |
| 36 | LED1/CFG_LDO0 | 4.7 kΩ to GND: with LED2, RGMII I/O from the 3.3 V at DVDD_RGMII (LED1 pulls up inside: unstrapped, the I/O would run from the internal 2.5 V LDO) |
| 37 | LED2/CFG_LDO1 | unconnected: pulls down inside (CFG_LDO1 = 0) |
| 40, 41 | HSOP, HSON | J1 TD+ (18), TD− (19) |
| 38, 39 | HSIP, HSIN | J1 RD+ (13), RD− (12) |
| 45, 46 | XTAL_I/XTAL_O, XTAL_O/XTAL_I | Y2 25 MHz crystal, 33 pF C0G to GND on each side (which pin is the input depends on the package version; the crystal does not care) |
| 48 | RBIAS | 2.49 kΩ 1 % to GND |
| 32 | LX | 2.2 µH (L4) to the 1.1 V core rail, 10 µF there |
| 4, 9, 47 | AVDDL | 1.1 V core rail, 100 nF each |
| 22 | DVDDL | 1.1 V core rail, 100 nF |
| 1, 12 | AVDD33 | 3V3 |
| 30 | DVDD33 | 3V3 |
| 31 | VDD33_LX | 3V3, 10 µF + 100 nF (the switcher's input) |
| 29 | DVDD_RGMII | 3V3, 4.7 µF + 100 nF |
| 2, 3, 5, 6, 7, 8, 10, 11 | TRXP0, TRXN0, TRXP1, TRXN1, TRXP2, TRXN2, TRXP3, TRXN3 | unconnected (copper side unused) |
| 44 | CLKOUT | unconnected (the MAC runs from the MCU's PLL) |
| 34 | ~{INT}/~{PME} | unconnected |
| 42, 33 | NC, RESERVED | unconnected |
| 43 | RESERVED_G | GND |
| 49 | GND | exposed pad, with thermal vias |

The firmware selects the operating mode (EXT 0xA001 bits 2:0: 101 for SGMII
modules, the chip being the SGMII MAC towards the module and the RGMII PHY
towards U1, learning the speed from the module's SGMII auto-negotiation;
001 fibre to RGMII for 1000BASE-X) and the RGMII clock delays (EXT 0xA003,
about 150 ps per step each way, plus the 2 ns RX_CLK delay of EXT 0xA001
bit 8).

### 4.4 SFP+ host connector (J1)

| Pin | Signal | Connects to |
|---|---|---|
| 1, 17, 20 | VeeT | GND |
| 10, 11, 14 | VeeR | GND |
| 2 | TX_FAULT | U1 PB14 |
| 3 | TX_DISABLE | U1 PB15 |
| 4 | SDA (MOD-DEF2) | U1 PB11 (pin 30) |
| 5 | SCL (MOD-DEF1) | U1 PB10 (pin 29) |
| 6 | MOD_ABS (MOD-DEF0) | U1 PC6 |
| 7 | RS0 | U1 PC7 |
| 8 | RX_LOS | U1 PC8 |
| 9 | RS1 | U1 PC9 |
| 12, 13 | RD−, RD+ | U2 serial input pair |
| 15 | VccR | SFP_3V3 through L2 |
| 16 | VccT | SFP_3V3 through L1 |
| 18, 19 | TD+, TD− | U2 serial output pair |
| cage | shield | chassis ground: tie to GND through 1 MΩ ∥ 1 nF |

SFP modules contain their own AC-coupling capacitors on both pairs, and the
bridge's serial pins are internally terminated for an AC-coupled
connection, so the pairs connect directly.

### 4.5 SFP footprint and symbol (KiCad)

`hardware/kicad/` holds a KiCad library; `gen_sfp.py` computes the SFP
footprint and symbol and `gen_lib.py` writes the library files:

- `nuts.pretty/SFP_TE_1888247-1_2007194-1.kicad_mod`: one footprint for the
  connector **and** the cage, since TE dimensions them as a single layout
  and separate footprints would trip each other's keep-outs. The cage goes
  in the BOM as a mechanical part without its own footprint.
- `nuts.kicad_sym`: symbol `SFP_Host`, pins 1–20 with SFP+ names, plus `SH`
  for the cage (chassis ground). The same library holds the `YT8531SH`,
  `TPS2553DBV`, and `LM66200DRL` symbols (not in KiCad's stock libraries), and `nuts.pretty`
  the Flipper header footprint `FlipperZero_GPIO_RightAngle` (pins 1–8 and
  9–18 on one row, 2.54 mm pitch, 17.78 mm between pins 8 and 9).

Sources: TE customer drawings C-2007194 rev D2 sheet 2 (recommended board
layout and detail D) and C-1888247 rev N1 sheet 3 (connector layout). The
positions were measured from the drawings' vector geometry. The generator
recomputes every printed TE dimension from its coordinates and stops if
one is off by more than 0.01 mm. An overlay of the footprint on TE's
drawing matched.

What the footprint contains:

| Feature | Count | Size | Notes |
|---|---|---|---|
| Connector pads | 20 | 2.00 × 0.50 mm, 0.80 pitch, rows 8.20 apart | Pins 1–10 on the row nearer the cage front |
| Locating posts | 2 | Ø1.55 mm, non-plated, 9.60 apart | |
| Cage tails, plating required | 11 | Ø1.05 (Ø0.85 for datum hole A) on 2 mm square pads | Pad `SH` |
| Cage holes, plating optional | 9 | Ø0.95 on 1.35 mm pads | Made plated, pad `SH` |
| Keep-outs (top copper) | 7 | | Cage ring: no tracks, vias or parts; pours allowed, so chassis ground connects by a zone. Cage interior: no parts. Around the posts: no tracks or vias |

Placing it: the **board edge goes on datum X**, drawn on `Dwgs.User` as
"BOARD EDGE = DATUM X". The cage nose overhangs the edge, and TE allows the
rest of the board edge to stand up to 2.48 mm further out (its 16.5 mm-wide
notch). Connect `SH` to chassis ground: in this design, GND through the
1 MΩ ∥ 1 nF network of §4.4.

### 4.6 Schematic (KiCad 10)

`hardware/kicad/nuts.kicad_pro` is the project: a root sheet and five
sheets, one per section of this file — Power (§3), MCU (§4.2), PHY bridge
(§4.3), SFP port (§4.4) and Flipper header (§4.1). [`nuts-schematic.pdf`](../hardware/kicad/nuts-schematic.pdf)
is a plot of it.

The schematic is **generated**, not drawn: `gen_sch.py` lists every part
with its value, footprint, MPN and pin-to-net connections, and `kischgen.py`
places the parts and writes the sheets. Every connected pin gets a short
wire and a net label (global when the net crosses sheets) or a power
symbol; unused pins get no-connect flags. To change the circuit, edit
`gen_sch.py` (and this file), then regenerate and check:

```bash
cd hardware/kicad && python3 gen_lib.py && python3 gen_sch.py && python3 check_sch.py
```

`check_sch.py` uses KiCad itself and fails on any of:

1. an ERC error (today: 0 errors, 0 warnings);
2. a difference between KiCad's exported netlist and the intended
   connections (`nets.json`, 74 nets, 354 pin connections): a net split or
   merged, misnamed, or a pin connected that should not be;
3. a footprint missing from KiCad's or the project's libraries (108 checked);
4. a reference not in `docs/bom.csv`, or a BOM line not in the schematic
   (108 references);
5. a U1/U2 pin number in §4.2/§4.3 whose name differs from the symbol's.
   U1 is KiCad's stock CH32V307 symbol, so this checks this file's MCU pin
   numbers against an independent source (116 pins compared).

Opening the project in KiCad and saving it is safe, but the generator
overwrites the sheets: once hand edits start, stop regenerating and run
only `check_sch.py`.

### 4.7 USB-C (J4) and test pads

| Part | Connection |
|---|---|
| J4 VBUS (A4, A9, B4, B9) | VBUS → U5 VIN1, U6 pin 5, 4.7 µF (a USB-C sink may have at most 10 µF), 10 k/20 k divider to PB5 |
| J4 CC1, CC2 | 5.1 kΩ 1 % to GND each: a USB-C sink, asking for default 5 V current. Each also goes through 1 kΩ (R29, R30) to an ADC input (PA6, PA4): the source's pull-up sets the voltage, 0.25–0.61 V for default USB power (0.5 A), 0.70–1.16 V for 1.5 A, 1.31–2.04 V for 3 A (USB Type-C spec, vRd). The firmware reads it, Self Test shows it, and a 10G module on a 0.5 A port gets a warning |
| J4 D+, D− (A6/B6, A7/B7) | USB_DP, USB_DM → U6 → U1 PB7, PB6 |
| J4 GND, shell | GND |
| J4 SBU1/2 | unconnected |
| U5 | VIN1 = VBUS, VIN2 = FZ_5V, VOUT = +5V, ON = GND (always on), ST unconnected |

Test pads (1 mm bare copper, not assembled; all on the bottom side, each
labeled on the bottom silkscreen at ≥ 0.80 mm height / 0.15 mm stroke):
`TP1` (`5V`) under the power corner, `TP2` (`3V3`), `TP4`/`TP14`/`TP15`/`TP16`
(`GND`) in a clean row along the Flipper center notch for short-ground scope
probing, `TP3` (`SFP3V3`) under `C9`/`U4`, `TP5` (`1V1`) beside `L4`'s 1.1 V
island, `TP8` (`RST`), `TP9` (`MDC`), `TP10` (`MDIO`) along the top edge
between `U1` and `U2`, and `TP11` (`GND`), `TP12` (`SDA`), `TP13` (`SCL`)
in the open bottom-right corner. Other nets' tracks and vias keep at least
0.35 mm from every test pad so a probe or ground spring has a solid web of
solder mask between it and adjacent copper.

## 5. Layout rules

- **Stack-up:** 4 layers, signal / ground / power / signal, **1.6 mm**
  thick. TE requires at least 1.5 mm under the SFP connector and cage
  (application spec 114-13120, §3.6). Flipper's drawing recommends
  1.0–1.2 mm, but the header pins are positioned from the face the header
  sits on, so a thicker board only makes the module slightly thicker.
  Solid ground under everything fast. Rev C is built on JLC's standard
  stack-up, **JLC04161H-7628** (0.21 mm of 7628 prepreg under each outer
  layer), because JLC's Economic assembly takes no other; the fast traces
  are therefore not impedance-matched (fab table below, and why that is
  fine at their lengths).
- **Serial pairs (U2 ↔ J1):** 1.25 Gbit/s, nominally 100 Ω differential
  (138–147 Ω as routed on the standard stack-up). Put U2 next to the cage;
  keep each pair short (as laid out: 11.6–17.2 mm), with as few layer
  changes as possible and no stubs. Short pairs are what make the
  impedance not matter.
- **RGMII (U1 ↔ U2):** 125 MHz clocks, twelve signals. Keep under 40 mm,
  route as two groups (TX with its clock, RX with its clock), match within
  a group to about 5 mm. No serpentine delay lines: the PHY adds the clock
  delays internally (set by firmware). 22 Ω series resistors R21/R22 sit
  at the source of each clock (§4.2).
- **Crystals** close to their pins, guard with ground, nothing routed
  underneath.
- **Module heat:** a 10G module dissipates up to 3 W into the cage. Copper
  pour with stitching vias around and under the cage, and keep the regulator
  away from it. Any enclosure needs vents at the cage.
- **Mechanical:** the cage lies across the board with its front on the
  right edge; the module sticks out sideways by its bezel depth plus its
  length. The header follows §4.1. The board is wider than Flipper's
  "regular" module outline (90 mm against 67.34 mm). Two 2.2 mm holes
  (H1 top-left, H2 bottom-right) and the cage itself are the anchor points
  for a printed bracket, which should also brace the header against the
  lever arm of a module being plugged in.
- **Cage holes:** drilled and plated per TE 114-13120 figure 2 (drill 1.15,
  1.05 or 0.95 mm by hole type; the cage's customer drawing says which).

### 5.1 The board (KiCad)

`hardware/kicad/nuts.kicad_pcb` is built in two steps:

1. `gen_pcb.py` reads the schematic's netlist (so the two cannot disagree,
   and every footprint stays linked to its symbol), draws the outline,
   sets the stack-up, rules and net classes, then `layout5.py` (Rev C,
   direct-coordinate cage-right / USB-C-left layout, using shared drawing
   helpers from `layout.py`) places the parts, routes every critical net by
   hand, fans every ground and `+3V3` pad out to its plane, and pours the
   planes.
2. `autoroute.py` routes the remaining slow control/debug nets with
   [Freerouting](https://github.com/freerouting/freerouting) 2.5.0
   (`app.freerouting:freerouting` on Maven Central; it needs Java 25),
   prunes unused escapes, widens every neck back to 0.15 mm, refills all
   zones, and keeps the first result KiCad's DRC passes.

```bash
cd hardware/kicad && python3 gen_pcb.py
```

```bash
cd hardware/kicad && FREEROUTING_JAR=/path/to/freerouting-2.5.0-executable.jar JAVA=/path/to/java25 python3 autoroute.py --passes 100
```

```bash
cd hardware/kicad && python3 drc.py
```

Pictures of the board, kept next to it and redrawn after each change: the
3D views of both sides (`nuts-board-top.png`, `nuts-board-bottom.png`) and
plots of the two inner layers with every hole cut out
(`nuts-board-in1-gnd.png`: the solid ground plane; `nuts-board-in2-power.png`:
the `+3V3` plane with its ground island under the serial pairs, the `1.1 V`
island under the bridge, and the `VDDA` island under the MCU):

```bash
cd hardware/kicad && python3 render_pcb.py
```

`drc.py` runs KiCad's DRC with the schematic-parity check, drill-spacing
check, and all custom Rev C layout rules. Current board (**Rev C,
`layout5.py`**): **fully routed — 0 DRC errors, 0 unconnected, 0
schematic-parity issues, 0 dangling vias/tracks, 0 silk-to-edge or
text-size warnings, drill spacing (315 holes/slots) ok, all layout rules
ok.** 248 vias, 934 mm of `F.Cu` and 1146 mm of `B.Cu` track, minimum track
width 0.150 mm (zero necked tracks), minimum drill 0.300 mm.

How `autoroute.py` keeps the router honest: hand-routed copper is locked;
outer ground pours are removed during routing and restored afterwards;
fully hand-routed planes, power rails, clocks, crystals, high-speed pairs,
and SFP control buses are hidden (`HIDDEN`) so the router only routes the
remaining slow nets; the cage-interior component keep-out is omitted from
the DSN; each KiCad step runs in a fresh process; unused escape vias are
pruned (`--prune`), all autorouter necks are widened back to 0.15 mm
(`--widen`), and any plane via within a few µm of a widened track is nudged
clear (`--repair`).

**Fabrication target: JLCPCB**, standard 4-layer Economic PCBA process.

| Setting | Value | Why |
|---|---|---|
| Layers / thickness | 4, 1.6 mm | TE needs ≥ 1.5 mm under the cage |
| Stack-up | **JLC's standard: JLC04161H-7628** (0.2104 mm 7628 prepreg under each outer layer, εr 4.4; 1.065 mm core) | JLC's Economic assembly takes the standard stack-up only |
| Impedance control | **No.** On this stack-up the traces are not matched, and need not be at these lengths | Field solver (`hardware/kicad/impedance.py`, 35 µm copper, 15 µm conformal mask at εr 3.8): RGMII 0.18 mm = 70 Ω; serial pairs as routed (0.15 mm) = 138–147 Ω differential; USB D+/D− ≈ 150 Ω. Per `si_check.py`, on the longest RGMII receive line (24.8 mm) a strong driver with 0.5 ns edges overshoots 21 % and rings back 8 %, settling well within the 4 ns bit, and boot calibration centers the sampling point; the bridge's RX drive strength can be lowered via EXT 0xA010 if needed (§7). The serial pairs (11.6–17.2 mm) settle within a sixth of the 800 ps bit (< 0.2 % eye narrowing). USB at 12.6–12.9 mm and 480 Mb/s is unaffected |
| Copper | 1 oz outer, 0.5 oz inner (JLC default) | |
| Min track / space | 0.15 / 0.15 mm everywhere as routed (JLC limit: 0.09 mm; zero necks left below 0.15 mm) | |
| Vias | 0.5 / 0.3 mm escapes and plane fan-out, 0.6 / 0.3 mm elsewhere; QFN thermal vias 0.5 / 0.3 mm (U1's 3×3 grid added by `layout5.py`; U2's 4×4 grid in its footprint widened to 0.3 mm) | Every hole ≥ 0.30 mm avoids JLC's small-hole surcharge |
| Via covering | Tented | |
| Surface finish | ENIG | Flat pads for the 0.4 mm-pitch QFNs (HASL domes bridge/tilt parts; OSP is not offered with Economic assembly) |
| Outline | **90 × 30 mm**, Flipper module bottom edge (shoulders and centre notch, drawing B9) with header pin 1 at x = 8.58 mm | Internal corners of the notch get the router's radius |

Layers: `F.Cu` signals and ground pour; `In1.Cu` solid unbroken ground;
`In2.Cu` `+3V3` plane with three mutually exclusive islands (`SERIAL_ISLAND`
GND under all `B.Cu` SGMII stretches, `V11_ISLAND` `PHY_1V1` under `U2`
with a 1.0 mm left copper bridge bypassing `U2`'s 4×4 thermal vias, and
`VDDA_ISLAND` under `U1` pin 13 to `FB1`/`C18`); `B.Cu` signals and ground
pour.

**Floor plan** (Rev C, `layout5.py`; all 92 assembled SMT parts on the top
side for single-sided Economic PCBA; only bare copper test/SWD pads on the
bottom):

- **SFP+ cage `J1`** at top-right (`y = 0.875..17.125 mm`, mouth 7.0 mm
  past the right edge, TE datum X = board edge): the module sticks out sideways
  in the plane of the Flipper, leaving a spacious 10.3 mm open strip below
  the cage. Its connector's high-speed rear row faces left towards `U2`.
- **Bridge PHY `U2`** (`rot = 270°`) left of the cage with serial pins
  facing right towards `J1`; crystal `Y2` and 0402 load caps `C24`/`C25`
  above the serial pairs; `RBIAS` (`R3`) and 0402 `3.3 V`/`1.1 V`
  decoupling row (`C27, C32, C31, C26, C33`) along the top edge; 1.1 V
  switcher (`L4`, `C41`), 3.3 V bulk/decoupling (`C30, C40, C35, C28, C29`),
  strap resistors (`R31, R32`), and `R22` below it.
- **Co-processor `U1`** (QFN-68, `rot = 90°`) left of `U2`, vertically
  aligned (`U2Y = U1Y + 1.0 mm`) so RGMII `TXD0–3` run dead-straight
  horizontally on `F.Cu`; `RXD0–3`, `RX_CTL`, `RX_CLK`, and `TX_CLK` wrap
  cleanly underneath on `F.Cu` with 45° chamfers and **zero vias** (`R21`
  at `U1` pin 16, `R22` at `U2` pin 28, `C19` directly at `U1` pin 13
  `VDDA`); crystal `Y1` and 0402 caps `C22`/`C23` sit below-left of `U1`.
- **5 RGB LEDs `D1–D5`** (Würth `1312020030000`, `C23582654`) in an evenly spaced row along
  the top-left beside mounting hole `H1`, each with its own 0402 `100 nF`
  decoupling cap (`C36, C37, C46, C47, C48`) directly underneath.
- **USB-C `J4`** on the left edge with ESD array `U6` (`SRV05-4`) and 0402
  CC/VBUS sense resistors (`R24–R30`) directly behind it.
- **Power corner** bottom-left: ideal-diode OR-ing switch `U5` (`LM66200`)
  with `C44` (`VBUS`) and `C1` (`FZ_5V`), feeding buck `U3` (`TLV62569`),
  input cap `C2`, feedback network `R1/R2/C4`, inductor `L3`, and output
  bulk `C3` (with direct `1.0 mm` `F.Cu` pour and 3 parallel `+3V3` / `GND`
  vias).
- **10.3 mm strip below the cage:** `SFP_VCCR`/`SFP_VCCT` filters (`L2/L1`,
  `C11/C8/C10/C38`), current-limited load switch `U4` (`TPS2553`) with
  `C5/R15/C9/R19/R20/C7`, UART series resistors `R18/R17` right above
  header pins 13/14, SFP pull-ups (`R10, R7, R6, R5, R8, R9`, ordered to
  match `J1`'s bottom cage exit doors with zero crossings), chassis RC
  (`R16/C43`), and mounting hole `H2` in the bottom-right corner.
- **Bottom side:** 4-pin bare-copper SWD pads `J3` (`3V3, GND, DIO, CLK`)
  below the front of the cage (all pin labels and `"3V3 only if unpowered"`
  printed cleanly above the pads), labeled test pads `TP1–TP16`, and
  `"NUTS REV C 2026-12"` silkscreen under the cage.

**Routed by hand** (`layout5.py`, exact coordinates, locked): all 14 RGMII
lines (`F.Cu`, 0 vias, 45° chamfers), both SGMII differential pairs over
`SERIAL_ISLAND` with GND stitching vias at every transition, `USB_DP`/`USB_DM`,
crystals `Y1`/`Y2` and `PHY_RBIAS`, the entire power corner (`VBUS`, `FZ_5V`,
`+5V`, `BUCK_SW`, `BUCK_FB`, `L3 -> C3`), `U1`/`U2` supply straps and
`PHY_1V1` switcher (`L4 -> C41` + 3 vias), `U4` + `SFP_3V3` bus + `L1/L2` +
`SFP_VCCR`/`SFP_VCCT`, the crossing-free SFP control bus (`SFP_RS1`,
`SFP_RS0`, `SFP_TX_DISABLE` through the left bottom cage door; `SFP_TX_FAULT`,
`SFP_MOD_ABS`, `SFP_RX_LOS`, and `R5–R10` stubs through the right bottom
cage doors), `MCU_TX`/`MCU_RX`/`FZ_TX`/`FZ_RX`/`SFP_PWR_EN`/`SFP_FAULT`,
and dedicated plane fan-out vias for every remaining `GND`/`+3V3` SMD pad.

**Autorouted** (Freerouting 2.5.0, then widened to 0.15 mm): `PHY_NRST`,
`PHY_MDC`, `PHY_MDIO`, `SFP_SCL`/`SFP_SDA` MCU legs and test pads,
`SWDIO`, `SWCLK`, `NRST`, `BOOT0`/`BOOT1`, `CC1`/`CC2`/`VBUS_DET`,
`RGB_DIN`..`RGB_D5`, `CHASSIS`, and `PHY_LED0`/`PHY_LED1`.

**Lengths as routed (Rev C, `layout5.py`)**

| Group | Lengths | Rule |
|---|---|---|
| Serial RX pair (`SFP_RD_P/N`) | 17.17 / 17.15 mm (0.02 mm skew, 2 vias each) | ≤ 30 mm, ≤ 1 mm intra-pair |
| Serial TX pair (`SFP_TD_P/N`) | 11.60 / 12.31 mm (0.71 mm skew, 2 vias each) | same |
| RGMII RX (`RXD0–3`, `RXCTL`) | 14.00–22.32 mm; `RXC` 24.84 mm incl. `R22`; 0 vias (`RX_CLK` beside other signals 0.4 mm) | ≤ 50 mm, group within 15 mm |
| RGMII TX (`TXD0–3`, `TXCTL`) | 9.11–9.61 mm (`TXD0–3` exact 9.11 mm); `TXC` 12.51 mm incl. `R21`; 0 vias | same |
| USB `D+` / `D-` | 12.58 mm (0 vias) / 12.87 mm (2 vias), 0.29 mm skew | short; not length-critical |

The receive group spans 10.8 mm (≈ 65 ps) and the transmit group 3.4 mm
(≈ 20 ps), far inside the ±500 ps data-to-clock budget RGMII allows; the
bridge sweeps clock delays in 150 ps steps at boot (DESIGN.md §9).

**Pre-order checks done** (`check_sch.py`, `drc.py`, `fab.py`, visual render
audit): ERC 0 errors / 0 warnings; schematic netlist & BOM 100% matched;
PCB DRC 0 errors, 0 unconnected, 0 parity issues, 0 dangling vias/tracks;
all 315 holes/slots ≥ 0.25 mm apart; all tracks ≥ 0.15 mm and drills ≥ 0.30 mm;
no drilled hole within 0.05 mm of solder paste; all custom SI/edge/cage/test-pad/pin-1
rules passed; all 33 JLCPCB BOM lines carry verified LCSC part numbers and
all 92 CPL parts are Top-layer only.

**Ordering at JLCPCB.** `python3 fab.py` writes `hardware/fab/`:
`nuts-gerbers.zip` (Gerbers and drill: upload it for the bare board),
`nuts-bom-jlc.csv` and `nuts-cpl-jlc.csv` (assembly), and assembly
drawings. Choose 4 layers, 1.6 mm, green solder mask, **no impedance control
(JLC's standard stack-up, JLC04161H-7628)**, **ENIG**, tented vias. Every
drilled hole is 0.3 mm or larger, so the default via option (0.3 mm) applies
and JLC's small-hole surcharge does not. The fast traces are not matched on
the standard stack-up (RGMII 70 Ω, serial pairs about 140 Ω), which at their
lengths costs nothing that matters (the fab table above). Keep ENIG: HASL's
domed pads are a common cause of bridges and tilted parts at the QFNs'
0.4 mm pitch, and OSP is not offered with Economic assembly.

**Assembly: Economic PCBA.** Every assembled part is on the top side, and
none of them is limited to Standard PCBA. Economic costs less to set up
(about $8 against $25), takes boards from 10 × 10 mm (so no edge rails), and
charges no feeder fee for basic parts or JLC's "preferred" extended parts
(FB1 is basic, U6 preferred). The extended parts left (U1, U2, U3, U4, U5,
J1's connector, J4, the two inductor values, the 2.49 kΩ RBIAS resistor,
the RGB LEDs, the crystal: 12 types) cost about $3 each per order. Setup,
stencil and those fees are per order, not per board, so assembling more
boards in one order (Economic takes 2–50) costs much less per board. JLC
makes 4-layer Economic boards in green only (one user's report). Still to
do by hand:

- LCSC part numbers are in docs/bom.csv for every assembled part (most
  passives from JLC's basic library). Check stock when ordering, U1's and
  U2's especially (a few hundred each). Chosen for JLC (see the BOM
  notes): SJK 7U25000E20UCG for both crystals (33 pF load caps), since JLC
  flags the first choice, YXC's C9006, as difficult to assemble; L3 the
  P-series DFE252012P-2R2M, the RGB LEDs as Würth 1312020030000 (`C23582654`,
  Economic PCBA / MSL 3 — Worldsemi's WS2812B-2020-V6 is Standard-only on JLC;
  Rev A/B: yellow-green LEDs, 2 V), U3's divider
  100k/21.5k + 30 pF (3.39 V nominal for SFP drop margin),
  U4's current limit with a basic 20 kΩ.
- Rotations: JLC's part orientations differ from KiCad's for some
  packages (QFNs, SOT-23s, the crystal); check every part in JLC's
  placement preview before paying, the RGB LEDs `D1–D5` especially (`fab.py`
  outputs `90.0°` for `C23582654` so the white Pin-1 dot / `DOUT` sits at the
  **bottom-right** corner, away from the top board edge and toward the next LED).
- Edge rails: Economic PCBA needs none. If JLC adds them anyway, or for
  Standard PCBA (70 × 70 mm at least), take JLC's ("added by JLCPCB"). The
  panel becomes 90 × 70 mm with the rails on the 90 mm edges. Check in the
  preview that they are not on the short ends: the USB-C receptacle
  overhangs the **left** edge by 0.5 mm and the cage the **right** edge by
  7.0 mm. The bottom edge follows the Flipper outline, so that rail
  meets the board only at the two header tabs. Planes stop 0.5 mm from the
  edge (a rule in `nuts.kicad_dru`), pads 1.0 mm and tracks and vias 0.8 mm,
  which leaves room for a V-cut or mouse bites. The board carries three
  dedicated JLCPCB Economic PCBA tooling holes (`TH1`–`TH3`: `1.152 mm`
  round NPTH with `0.148 mm` solder mask expansion, excluded from BOM/CPL)
  at `(2.00, 20.20)`, `(86.80, 3.30)` (inside the empty front half of the
  cage, which is hand-soldered after reflow), and `(87.40, 19.60)`, so
  JLCPCB does not place tooling holes automatically. To
  remove the rails, clamp the board right up to the groove and snap them
  off, or cut along it; don't bend them off by hand. The capacitors near the
  edges lie parallel to them, the orientation least likely to crack.
- The QFNs' exposed-pad vias are open in the pad (0.3 mm drills), none of
  them under solder paste, so none drains the paste printed for the pad: U1's
  nine sit on the crossings of the gaps between its footprint's 16 paste
  windows; U2's footprint (KiCad's thermal-via QFN-48 in `nuts.pretty`, drills
  widened from 0.2 mm) has its nine paste windows moved between its 16 vias
  (KiCad's own windows covered every one of them), 51 % of the pad. No other
  via has its hole in a pad either; `drc.py` checks both. JLC's via-in-pad
  filling is not needed.
- The bottom silkscreen carries "NUTS REV C 2026-12" under the cage, to
  tell Rev C boards from Rev A ones on the bench.
- J1: JLC places the SMT connector (1888247-1); the cage (2007194-1,
  LCSC C5334085) goes on by hand after reflow. J2 (two right-angle male
  headers on one footprint, through-hole) is hand-soldered and left out of
  the assembly files.

## 6. Before ordering a PCB (optional)

The module side of the firmware can be proven on a bought CH32V307
evaluation board with an SFP breakout: 3.3 V (from a supply that can
deliver 1 A), GND, SDA → PB11, SCL → PB10, MOD_ABS → PC6, TX_DISABLE → PB15,
plus UART, 5 V and GND to the Flipper. Self Test will report the bridge as
missing, which is expected; SFP Info, Link, TDR and BER work without it.
Build the firmware with `make XTAL_MHZ=8`: the evaluation boards carry
an 8 MHz crystal, the Nuts board a 25 MHz one. This answers the module questions (is the PHY reachable, are SNR and error
counters meaningful) before any money goes into a board.

## 7. Bring-up

1. **Power.** No module. 3V3 within 3.32–3.45 V (3.39 V nominal); SFP_3V3 off until the app
   runs, then 3.3 V at the cage.
2. **MCU.** Flash the firmware from `release/` (`nuts-board-*.hex`, or build
   `fw/ch32v307/build/nuts.bin`) with a WCH-LinkE on J3, or without one through
   the chip's boot loader: BOOT0 (Flipper-header pin 6) held high at power-up,
   then USB or serial (`release/README.md`).
   Without a Flipper, `tools/nuts_cli.py --port … hello` through a 3.3 V
   USB-serial adapter on header pins 13/14/8 checks the UART link, and
   every later step can be run the same way. USB-C to a laptop works too:
   the board appears as a serial port (`--port /dev/ttyACM0` or COMx). Or
   open either port in a terminal (PuTTY, `screen`) and press Ctrl-]: a
   `nuts>` prompt means the console works, and every step below can be
   typed (`bringup`, `selftest`, `sfp`, `link`, ...).
   After the boot animation the five LEDs show the board's state (DESIGN.md §2): D3 breathing amber means that
   the 25 MHz crystal did not start and the chip is running on its internal oscillator. In the Flipper app, About shows the board's
   firmware version: the UART link works.
3. **Bring-up Test** (Flipper menu, `nuts_cli.py --port … bringup`, or `bringup` in a terminal),
   first with an empty cage, then with a module. Each part gets a verdict:
   the crystal; the bridge PHY (reset pulse, MDIO, its ID); the **RGMII
   timing grid**: every transmit setting (the bridge's TX clock delay on or
   off, the MAC's TXC normal or inverted, delay steps 0–7) with how many of
   16 frames did not reach the bridge's frame checker intact (`o` none, `1`–`F`,
   `X` all), the setting chosen (the clean one farthest from settings with
   errors; the firmware does the same at every boot), and the receive
   direction with the bridge's RX clock delay on and off. A healthy board
   shows a run of several `o` with errors rising on either side; a grid with
   no `o` at all points at a broken TXD/TX_CTL/TXC line, scattered `o`
   that move between runs at noise (supply, ground, the 125 MHz clock). The
   console's `rgmii` command repeats this and adds experiments: `rgmii clk
   pll` runs the MAC from the MCU's own PLL instead of the bridge's CLK125
   pin (`rgmii clk pin` back), `rgmii lines` toggles each TXD line on its own
   (and all four together), and the receive lines break lost frames down into
   CRC, RX_ER, overflow and missed. `rgmii rx` sends frames of 64 to 1514
   bytes through the bridge's loopback under three DMA settings (burst 1,
   burst 32, burst 32 with receive store-and-forward), keeps the best, and
   compares damaged frames bit by bit with what was sent: which bit of the
   byte goes wrong (b0–3 sampled on RXC's rising edge, b4–7 on the falling
   one) and how far into the frame.
   If receive errors show up, the bridge's RGMII output strength is the knob
   for the unmatched lines of the standard stack-up (§5.1): `bridge 2 a010`
   reads it (0x6BFF after reset per the datasheet: RX_CLK strength 3 in bits 15:13, RXD/RX_CTL
   strength 3 split over bit 12 and bits 5:4, each 0–7), and `bridge 2 a010
   2bdf` sets both to 1, a weaker driver that rings less on the 70 Ω lines;
   then run `rgmii rx` and the bring-up test again. The setting lasts until
   the bridge is reset.
   Then an **RGMII loopback at 1 Gbit/s** through the bridge (48 frames out to the bridge
   and back, every data line toggled both ways; set up as Linux does for this
   chip). On a failure each direction is then tested on its own: the
   bridge's frame checker counts what the MAC sends it (MCU → bridge), and
   its packet generator sends frames the MAC counts (bridge → MCU), damaged
   ones included (the MAC drops those). The report names the failing
   direction and its pins. Then the cage with a
   module in it (presence, module supply, I²C); USB power and data link;
   the LEDs, by eye: each RGB LED lights red, green and blue in turn
   (five chained LEDs, `D1–D5`). A colour that never lights is a
   dead die; an LED that stays dark, with every one after it, points at the
   data line into it. (Rev A/B boards blink their two LEDs and check the
   button, with their own firmware.)
4. **Self Test.** "Bridge PHY: OK" proves MDIO, the PHY's reset and its
   crystal. "MAC: OK" proves the 125 MHz clock and RGMII receive clock
   reach the MCU. "RGMII timing: OK" means the boot calibration found a
   clean transmit setting.
5. **SFP Info** with the multi-gig module: a start-up countdown, then vendor
   and part (I²C works), "PHY: AQR113C" (or the CUX's ID: note it),
   "Access: RollBall".
6. **Link** against a multi-gig switch port: 10G/5G/2.5G, partner abilities,
   SNR per pair. The console's `link` adds "Data side: XFI".
7. **IP Config** (DHCP). The first test that moves frames, through MAC →
   RGMII → bridge → SGMII → module: the module drops to 1G with SGMII on its
   data side (DESIGN.md §3). Then the console's `link` at 1G shows "Data side: SGMII". If it
   fails, the screen says where: "The module's PHY is not ready" (it kept
   restarting for 15 s), "data side is XFI, not SGMII", or the module's count
   of frames from the board (zero: nothing reached the module, suspect the
   bridge side; non-zero: the module sent them on). If the link is up and
   frames reach the module but DHCP still fails, look at the bring-up
   test's RGMII grid: a narrow clean window (one or two `o`) is marginal.
8. **Link** again: back at full rate, "Data side: XFI" (only the ≤ 1G
   settings changed).
9. **TDR** with the multi-gig module, on a cable of known length with its
   far end unplugged: every pair "open" at that length. Then plugged into a
   switch: "terminated" and the length. (The PHY measures in metres itself;
   this confirms the register layout taken from its predecessors.)
10. **With a 1G 88E1111 module, if you have one:** TDR on the same cable
    (set NVP until it reads right), and IP Config, which also tells a
    multi-gig problem from a board problem.
11. **Two boards (Packet Loss).** Put the second board at the far end of a
    cable on a USB-C power bank: after 5 s it becomes a remote peer. Run Packet
    Loss from the first at 1G, 100M and 10M (Settings, Speed Limit; an
    AQR113C module does not do 10M) and expect no loss. Note the rate the two boards reach; it is the test's real
    sensitivity. With multi-gig modules at both ends, a far end that answers
    shows that its module switched its data side to SGMII too.

## 8. Rev C summary & bench verification notes

### Rev C architecture (`hardware/kicad/layout5.py`, schematic REV "C")

Clean cage-right, USB-C-left 90 × 30 mm 4-layer board (`JLC04161H-7628`, 1.6 mm, ENIG, single-sided top Economic PCBA):

- **Bridge (`YT8531SH-CA`):** RGMII pins match `U1` in reverse order, allowing all 14 RGMII lines on `F.Cu` over unbroken `In1` GND with **0 vias** and 45° chamfers (`TXD0–3` straight at `9.11 mm`, `RX_CLK` spaced `0.4 mm`, source resistors `R21`/`R22` at pin 16 / pin 28). Runs from `3.3 V` alone via its internal `1.1 V` switcher (`L4`, `C41`, 3 parallel output vias, `C31–C34` `1.7–3.4 mm` from each `1.1 V` pin, widened `V11_ISLAND` on `In2`).
- **SGMII over `In2` GND:** Both `1.25 Gbit/s` pairs (`11.6–17.2 mm`, `0.02 mm` RX skew / `0.71 mm` TX skew) cross the cage wall on `B.Cu` exclusively over `SERIAL_ISLAND` (`In2` GND) with GND stitching vias at every layer transition.
- **Power & protection:** `U5` (`LM66200`) ideal-diode OR-ing, `U3` (`TLV62569`) 3.3 V buck with tight `C2` loop and `1.0 mm` `L3 -> C3` pour + 3 parallel `+3V3`/`GND` vias, `U4` (`TPS2553`) `1.2–1.375 A` current-limited SFP load switch with `FAULT` on `PA15` (`R20`), matched `10 µF` `VccT`/`VccR` filters (`C38`/`C7`), and `U6` (`SRV05-4`, `~1 pF` per USB line).
- **5 RGB LEDs & 4-pin SWD:** Five Würth `1312020030000` (`C23582654`) LEDs (`D1–D5`) on `+3V3` along top-left with individual `100 nF` 0402 caps (`C36, C37, C46, C47, C48`); `J3` is a 4-pin bottom bare-copper SWD row (`3V3, GND, DIO, CLK`) outside the cage (`NRST` is on Flipper header pin 7).
- **Manufacturability (`drc.py`):** All tracks `≥ 0.15 mm`, all drills `≥ 0.30 mm`, drill-to-drill `≥ 0.25 mm`, `1.0 mm` pad / `0.8 mm` copper edge backoff, zero vias under solder paste, and pin-in-paste on `J4`'s four USB-C shell legs.

### Bench verification & assembly notes

- **Verified on Rev C hardware:** 25 MHz crystal & 96 MHz PLL, YT8531SH RGMII 1G calibration (`c6 +1.05 ns` TX / `+1.65 ns` RX) and 1514 B 16/16 + 48/48 1G loopback, USB-C High-Speed CDC-ACM serial enumeration, TPS2553 hot-plug soft-start, all 5 Würth RGB LEDs, Flipper-native WCH-ISP UART flashing on blank boards, 1G SGMII / 1000BASE-X traffic, and 10G copper diagnostics (AQR113C, BCM84891L, 88X3310, 88E1111, CUX3510C, optics).
- **JLCPCB `J4` USB-C preview check:** Always verify `J4` (`TYPE-C-31-M-12`) position/rotation in JLCPCB's 3D placement preview before submitting an order; JLC's centroid origin for this receptacle can occasionally shift off the board edge and require a quick preview adjustment.
- **`U6` (`SRV05-4`) VBUS sense note:** When powered solely by the Flipper (no USB-C cable plugged in), the MCU's 3.3 V USB D+ pull-up leaks through `U6`'s upper steering diode onto the floating `VBUS` pin (~1.75 V on `PB5`). Firmware (`hal_usb_power()`) confirms real USB-C power via `CC1`/`CC2` pull-up voltage (`≥ 150 mV`) or active USB enumeration, eliminating false USB-power detection.
- **Future optional item:** Request a permanent project USB PID from pid.codes (currently using test VID/PID `1209:0001`).
