# Module: 10Gtek (OEM) `ASF-GE-T`

> Auto-generated from `db/modules/10gtek_asf-ge-t.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Module ID:** `10gtek_asf-ge-t`
- **Chipset:** [Marvell `88E1111 (Alaska 1G)`](../chipsets/marvell_88e1111.md) (`0x01410CC2`)
- **PHY Firmware:** `ROM (hardware state machine, rev B2)`
- **Form Factor / Media / Reach:** `SFP` / `copper` / `100 m`
- **Bench Unit Status:** `active` (last tested `2026-12-15`)

## Quirks & Warnings

- **ℹ️ INFO:** Raw 1 KB 24C08 EEPROM responds across 0x50..0x53 (with 0x51..0x53 blank 0xFF and EEPROM ID/lock page responding at 0x58..0x5B). Do not write A2h page select byte 0x7F.
- **ℹ️ INFO:** Boots in 1000BASE-X without clock (reg 27 = 0x9088, reg 0 = 0x0140); switches cleanly to SGMII-without-clock (reg 27 = 0x9084, reg 4 = 0x0DE1, reg 9 = 0x0F00, reg 0 = 0x9140) and runs live Marvell 88E1111 VCT/TDR (reg 28 across reg 22 = 0..3).

## Hardware, Bus & EEPROM Profile

| Field | Value |
|---|---|
| **A0h Vendor / Part / Rev** | `OEM` / `SFP-GE-T` / `` |
| **A0h Serial / Date / OUI** | `CS3GE1Q47217` / `260621` / `00:00:00` |
| **I2C Addresses** | `0x50`, `0x51`, `0x52`, `0x53`, `0x56`, `0x58`, `0x59`, `0x5A`, `0x5B` |
| **Live A2h DOM** | `no` |
| **Management Protocol** | `direct_i2c_c22` @ `0x56` (0.5–1 ms) |
| **RollBall Config** | `n/a` |
| **Management MCU** | none (raw 24C08 EEPROM at 0x50..0x53 + ID page 0x58..0x5B + direct I2C-to-C22 Marvell 88E1111 at 0x56) |
| **Thermals** | Idle die: `—`, 10G die: `—`, 10G DOM: `—`, Vcc: `—` |
| **`TX_DIS` Pin** | Kept at 0. |
| **`RS0` / `RS1` Pins** | Kept at 0, 0. |
| **`RX_LOS` / `TX_FAULT`** | RX_LOS: 0 (normal).; TX_FAULT: 0 (normal). |

## Effective Test Capabilities (Inherited from Chipset + Overrides)

| Capability | Status | How to Run | Notes |
|---|---|---|---|
| **Copper Speeds & AN Forcing** | ⚠️ Partial / limited | `c22 wr 56 1B 9084 (SGMII-no-clk), c22 wr 56 4 0DE1, c22 wr 56 9 0F00, c22 wr 56 0 9140` | 1000M FD verified live between Avago B1 and CXtec B2. GLC-T modules boot in 1000BASE-X with AN off (reg0=0x0140) and may stay down at 100M/10M depending on GLC-T hardware straps. |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ✅ Verified live | `c22 wr 56 1B 9084 && c22 wr 56 0 9140 (switch from default 0x9088 1000BASE-X to SGMII-without-clock to Copper)` | Verified live: Page 1 Reg 0 transitions to 0x1140 (SGMII AN enabled) and enables standalone copper 1000BASE-T bring-up. |
| **Internal Die Temp Sensor** | ❌ Unsupported by silicon | — | 88E1111 has no internal temperature sensor. |
| **Active-Link SNR / Skew / Swap** | ⚠️ Partial / limited | `c22 rd 56 11 (Reg 17: speed, duplex, MDI/MDI-X, polarity, cable length bucket); c22 rd 56 A (Reg 10: Master/Slave, RX OK, idle errors); c22 rd 56 15 (Reg 21: RX err cnt)` | Provides MDI/MDI-X, polarity, Master/Slave, RX error count, and coarse cable length bucket, but no 10GBASE-T per-pair SNR/skew. |
| **Active-Link Cable Length** | ✅ Verified live | `Read Reg 17 bits 9:7: 0=<50m, 1=50-80m, 2=80-110m, 3=110-140m, 4=>140m` | Verified live (<50m bucket at 1000M FD). |
| **LDPC / PCS BER & Histogram** | ❌ Unsupported by silicon | — | 1000BASE-T uses PAM-5 / Trellis, not 10G LDPC. |
| **Basic TDR / VCT (Fault + Dist)** | ✅ Verified live | `Force link down (reg0=0x0140), write reg29=0x0018, reg30=0x00C2/0x00CA/0x00C2, reg28=0x8000, reg29=0x0018, reg30=0x0042, wait ~3s, then read reg28 across reg22=0..3 (cm = (8018*d - 287510)/100 for d>=36)` | Mainline Linux m88e1111_vct_cable_test_* verified live: 0x10FF (OK/Normal, 100 ohm terminated) with peer ON, and 0x0E2B (d=43 -> 5.72 m reflection on pairs 0 & 1) with peer OFF. |
| **Extended Raw-Waveform TDR** | ❌ Unsupported by silicon | — | Legacy VCT returns fault code + single peak distance/amplitude only (no raw waveform capture). |
| **RF Tone Gen & Power Detector** | ❌ Unsupported by silicon | — | Not supported on 88E1111. |
| **4-Pair Noise PSD** | ❌ Unsupported by silicon | — | Not supported on 88E1111. |
| **Copper Wire-Speed PktGen** | ⬜ Not yet tested | — | Not tested on 1G modules. |
| **Copper Hardware PktChk / FCS** | ⬜ Not yet tested | — | Not tested on 1G modules. |
| **Copper Deep Line Loopback** | ⬜ Not yet tested | — | Not tested on 1G modules. |
| **Host SerDes Loopback** | ⬜ Not yet tested | — | Not tested on 1G modules. |
| **Optical SFF-8472 DOM** | ❌ Unsupported by silicon | — | 1G copper SFP (no live DOM even when 0x51 EEPROM is populated). |

## Bench Log & Artifacts

- **Tested Link Partners:** Baudcom BDTR-GB-P1RC
- **Highlights:** Verified genuine Marvell 88E1111 Rev B2 (0x01410CC2) at I2C 0x56, SGMII mode switch (reg 27 = 0x9084), brief 1G copper link bring-up against Baudcom, and working Marvell VCT/TDR (0x10FF terminated with peer ON; 0x5828/0x5728 Open @ 3.32m on Pairs C & D with peer OFF).
- **Backup Directory:** [`captures/10gtek_asf-ge-t`](../../../captures/10gtek_asf-ge-t/backup.json)
