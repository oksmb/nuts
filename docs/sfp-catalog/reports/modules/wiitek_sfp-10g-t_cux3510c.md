# Module: Wiitek `SFP-10G-T (rev 1)`

> Auto-generated from `db/modules/wiitek_sfp-10g-t_cux3510c.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Module ID:** `wiitek_sfp-10g-t_cux3510c`
- **Chipset:** [Marvell `CUX3510C (Alaska M/X)`](../chipsets/marvell_cux3510c.md) (`0x002B0BCC`)
- **PHY Firmware:** `11.0.1.0 (1.C011=0x0B00, 1.C012=0x0100)`
- **Form Factor / Media / Reach:** `SFP+` / `copper` / `30 m`
- **Bench Unit Status:** `bricked_in_0x57_bootloader` (last tested `2026-12-06`)

## Quirks & Warnings

- **🚨 CRITICAL:** THE *.xx64 LANDMINE (reproduced 2-for-2): Writing 0x64 to A2h Page 0x03 reg 0x83 — which happens automatically on ANY RollBall C45 read/write whose low register byte is 0x64 (e.g. 1E.C464, 03.8064) — IMMEDIATELY trips the GD32E230F8 'V10' MCU into a persistent custom I2C IAP bootloader at 0x57 (TX_FAULT=1; 0x50/0x51/0x56 vanish across power cycles). Guarded in host/sfp_lab.py (block_reg_lo_64=True).
- **⚠️ WARNING:** RollBall latency is ~300-365 ms per single C45 register read (~40x slower than 10Gtek); requires 'rb cfg 2000 500 1'.
- **ℹ️ INFO:** 0x57 IAP bootloader (final forensics): boots in 17.8 ms, works at 100 & 400 kHz, uses an 8-bit auto-incrementing ring pointer where writes to 0x40..0xFF store into ram_buf[reg-0x40] (192B, readable at 0x00..0xBF), reads at 0xC0..0xFF always return 0x00, and writes to 0x00..0x3F are write-only. Exhaustive sweep of all 256 1-byte writes, all 65,536 2-byte (reg, val) pairs (including against a 0xAA-filled buffer), repeated-START reads, checksummed 3-8B frames, and password+command combos ('csww', 'V10', 'FFFFFFFF', '00001011') produced zero state changes — confirming the IAP exit/flash protocol requires a proprietary multi-byte command/auth sequence.

## Hardware, Bus & EEPROM Profile

| Field | Value |
|---|---|
| **A0h Vendor / Part / Rev** | `Wiitek` / `SFP-10G-T` / `1` |
| **A0h Serial / Date / OUI** | `WAMZ012603117C` / `260311` / `00:1b:21` |
| **I2C Addresses** | `0x50`, `0x51`, `0x56` |
| **Live A2h DOM** | `no` |
| **Management Protocol** | `rollball` @ `0x51` (300–365 ms) |
| **RollBall Config** | `rb cfg 2000 500 1` |
| **Management MCU** | GigaDevice GD32E230F8 (QFN-20, Cortex-M23 r1p0, 64 KB Flash, FW 'V10' / 'csww') |
| **Thermals** | Idle die: `43 °C`, 10G die: `54 °C`, 10G DOM: `—`, Vcc: `—` |
| **`TX_DIS` Pin** | Does not exit 0x57 bootloader; normal operation not separately pin-tested. |
| **`RS0` / `RS1` Pins** | Kept at 0, 0. |
| **`RX_LOS` / `TX_FAULT`** | RX_LOS: 1 when in 0x57 bootloader / unlinked.; TX_FAULT: 0 normal; asserts 1 permanently when MCU is parked in 0x57 IAP bootloader. |

## Physical Teardown & SWD

| Field | Value |
|---|---|
| **pcb_rev** | WT_572_V2_2 (mfg week 4925) |
| **phy_marking** | MARVELL CUX3510C (bare-die flip-chip BGA, date code 2528) |
| **mcu_marking** | GD E230F8 (GigaDevice GD32E230F8 QFN-20, date code 2543) |
| **spi_flash** | Discrete 8-pin SPI NOR flash (stores CUX3510C PHY FW 11.0.1.0) |
| **xtal_mhz** | 25.0 |
| **buck_count** | 3 |
| **swd_pad_pinout** | 2x2 gold pads on PHY side (CUX3510C at top, SFP+ edge fingers at bottom): top-left=SWDIO (PA13), top-right=GND, bottom-left=3V3, bottom-right=SWCLK (PA14) |
| **swd_protection** | FMC_OBSTAT (0x4002201C) = 0xFFFFFF02 -> SPC Level 1 (flash readout blocked over SWD, but PLEVEL_BIT1=0 so mass-erase to Level 0 is still possible) |

## Effective Test Capabilities (Inherited from Chipset + Overrides)

| Capability | Status | How to Run | Notes |
|---|---|---|---|
| **Copper Speeds & AN Forcing** | ✅ Verified live | `Standard C45 AN regs 7.0010, 7.0020, 7.8000, 7.0000=0x3200 (or force from link partner)` | Verified live 100M, 1G, 2.5G, 5G, and 10G against 10Gtek. |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ✅ Verified live | `Write 1F.F001 = 0x8004 (SWRST + MACTYPE=4: 10GBASE-R + auto-SGMII for <=1G); restore 0x8006` | Verified 1F.F001=0x8004 enables SGMII in-band AN (4.2000 shifts 0x0140 -> 0x1140 @ 1G, 0x3140 @ 100M). Bit 11 (0x0800) auto-sets when link is down and clears when linked. |
| **Internal Die Temp Sensor** | ✅ Verified live | `Read (3.8042 & 0xFF) - 75 C (uses 88E2110 PCS temp register, NOT 1F.F08C)` | Live out of the box with no init required: 42-54 C linked @ 10G, 43-44 C idle. |
| **Active-Link SNR / Skew / Swap** | ✅ Verified live | `Read IEEE 802.3an 1.0082..1.0092 (avoid any *.xx64 reg on Wiitek V10 MCU!)` | Both Operating SNR and Minimum SNR work live at 2.5G/5G/10G (saturates at +9.5 dB on 5G/2.5G). |
| **Active-Link Cable Length** | 🔒 NDA-locked / unexposed | — | Not exposed publicly. |
| **LDPC / PCS BER & Histogram** | ⚠️ Partial / limited | `Read IEEE 10GBASE-T PCS Status 1/2 at 3.0020..3.0021` | Standard IEEE PCS status only; no LDPC iteration histogram. |
| **Basic TDR / VCT (Fault + Dist)** | 🔒 NDA-locked / unexposed | — | Marvell VCT/TDR is NDA-locked. |
| **Extended Raw-Waveform TDR** | 🔒 NDA-locked / unexposed | — | Not publicly documented. |
| **RF Tone Gen & Power Detector** | 🔒 NDA-locked / unexposed | — | Not publicly documented. |
| **4-Pair Noise PSD** | 🔒 NDA-locked / unexposed | — | Not publicly documented. |
| **Copper Wire-Speed PktGen** | ❌ Unsupported by silicon | — | Standard 88X3310 packet generator offsets 3.F010 and 4.F010 are unpopulated (read/write 0x0000). |
| **Copper Hardware PktChk / FCS** | ❌ Unsupported by silicon | — | Unpopulated at 3.F010/4.F010. |
| **Copper Deep Line Loopback** | 🔒 NDA-locked / unexposed | — | Loopback bits latch cleanly without dropping 10G link, but did not loop 10G copper CRPAT frames back to the link partner. |
| **Host SerDes Loopback** | ⚠️ Partial / limited | `Set 4.1000 bit 14 or 4.F003 bit 12` | Bits latch cleanly; requires live host SerDes traffic to verify. |
| **Optical SFF-8472 DOM** | ❌ Unsupported by silicon | — | Copper PHY; use 3.8042 for live die temp. |

## Bench Log & Artifacts

- **Tested Link Partners:** Wiitek SFP-10G-T, 10Gtek ASF-10G2-T
- **Highlights:** Verified cool 42-54 C operation, 5-speed copper, 1F.F001=0x8004 host SGMII, and IEEE Op/Min SNR; discovered the *.xx64 MCU bootloader trap and confirmed bare-die CUX3510C + SPC Level 1 GD32E230F8 via physical teardown and OpenOCD SWD.
- **Backup Directory:** [`backups/wiitek_initial`](../../../backups/wiitek_initial/backup.json)
- **Captures:** [`wiitek_mmd3_1f.json`](../../../captures/wiitek_mmd3_1f.json), [`wiitek_mmd1_pktgen.json`](../../../captures/wiitek_mmd1_pktgen.json)
