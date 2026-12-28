# Module: TP-Link Omada `SM331T(UN) v3.6`

> Auto-generated from `db/modules/omada_sm331t.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Module ID:** `omada_sm331t`
- **Chipset:** [Unknown (Opaque 1G Copper) `1000BASE-T SFP (No I2C PHY Access)`](../chipsets/opaque_1g_copper_no_i2c.md) (`N/A (no 0x56 C22 PHY; volatile 0x54 block)`)
- **PHY Firmware:** `unknown (not exposed as standard C22/C45 MDIO)`
- **Form Factor / Media / Reach:** `SFP` / `copper` / `100 m`
- **Bench Unit Status:** `active` (last tested `2026-12-15`)

## Quirks & Warnings

- **⚠️ WARNING:** No standard Clause 22 PHY at I2C 0x56 (and no RollBall). Instead responds at I2C 0x54 with a 128-byte volatile register block (0x00..0x7F, 0x80..0xFF=0xFF) where byte 0x78 tracks live copper link state (0x03=1G link UP, 0x0E=link DOWN) and byte 0x00 is volatile writable RAM (resets to 0x00 on power cycle).
- **ℹ️ INFO:** Unlike Baudcom BDTR-GB-P1RC, maintains a rock-solid standalone 1000BASE-T FD link (advertises ANLPAR=0xCDE1 + 1000BASE-T FD) even with no host 1000BASE-X SerDes carrier, and honors hardware TX_DIS cleanly.
- **ℹ️ INFO:** A0h encodes connector=0x07 (LC) and compliance=1000BASE-SX (standard fixed-1G copper SFP switch-compat coding); 0x51..0x53 of the 24C08 EEPROM are blank 0xFF (diag_mon_type=0x00).

## Hardware, Bus & EEPROM Profile

| Field | Value |
|---|---|
| **A0h Vendor / Part / Rev** | `TP-Link` / `SM331T(UN)` / `3.6` |
| **A0h Serial / Date / OUI** | `Y25C227001825` / `260109` / `00:00:00` |
| **I2C Addresses** | `0x50`, `0x51`, `0x52`, `0x53`, `0x54` |
| **Live A2h DOM** | `no` |
| **Management Protocol** | `none` @ `0x54 (proprietary volatile 128B block, not C22 MDIO)` (0.5–1 ms) |
| **RollBall Config** | `n/a` |
| **Management MCU** | raw 24C08 EEPROM (0x50..0x53) + unknown volatile controller/PHY I2C slave at 0x54 |
| **Thermals** | Idle die: `—`, 10G die: `—`, 10G DOM: `—`, Vcc: `—` |
| **`TX_DIS` Pin** | Verified live: TX_DIS=1 cleanly drops the 1000BASE-T copper link (partner 88E1111 drops to DOWN) while 0x54 stays on the I2C bus; TX_DIS=0 cleanly restores 1000M FD link. |
| **`RS0` / `RS1` Pins** | Kept at 0, 0. |
| **`RX_LOS` / `TX_FAULT`** | RX_LOS: 0 (pulled low continuously on standalone bench).; TX_FAULT: 0 (normal). |

## Effective Test Capabilities (Inherited from Chipset + Overrides)

| Capability | Status | How to Run | Notes |
|---|---|---|---|
| **Copper Speeds & AN Forcing** | ⚠️ Partial / limited | — | Hardware-strapped 1000BASE-T / 1000BASE-X media conversion; no I2C speed control. |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ❌ Unsupported by silicon | — | No I2C access to PHY. |
| **Internal Die Temp Sensor** | ❌ Unsupported by silicon | — | No live DOM or PHY temp sensor. |
| **Active-Link SNR / Skew / Swap** | ❌ Unsupported by silicon | — | No I2C access to PHY. |
| **Active-Link Cable Length** | ❌ Unsupported by silicon | — | No I2C access to PHY. |
| **LDPC / PCS BER & Histogram** | ❌ Unsupported by silicon | — | 1G copper PHY, no I2C access. |
| **Basic TDR / VCT (Fault + Dist)** | ❌ Unsupported by silicon | — | No I2C access to PHY. |
| **Extended Raw-Waveform TDR** | ❌ Unsupported by silicon | — | No I2C access to PHY. |
| **RF Tone Gen & Power Detector** | ❌ Unsupported by silicon | — | No I2C access to PHY. |
| **4-Pair Noise PSD** | ❌ Unsupported by silicon | — | No I2C access to PHY. |
| **Copper Wire-Speed PktGen** | ❌ Unsupported by silicon | — | No I2C access to PHY. |
| **Copper Hardware PktChk / FCS** | ❌ Unsupported by silicon | — | No I2C access to PHY. |
| **Copper Deep Line Loopback** | ❌ Unsupported by silicon | — | No I2C access to PHY. |
| **Host SerDes Loopback** | ❌ Unsupported by silicon | — | No I2C access to PHY. |
| **Optical SFF-8472 DOM** | ❌ Unsupported by silicon | — | Copper SFP (some variants spoof static optical DOM bytes in raw 24C08 EEPROM at 0x51). |

## Bench Log & Artifacts

- **Tested Link Partners:** 10Gtek ASF-GE2-T (88E1111)
- **Highlights:** Verified rock-solid standalone 1000M FD copper link and clean TX_DIS link shutoff against 10Gtek ASF-GE2-T; discovered proprietary volatile 128B I2C block at 0x54 with live link-state byte at 0x78 (0x03=UP, 0x0E=DOWN), but no standard C22/C45 MDIO diagnostic access.
- **Backup Directory:** [`captures/omada_sm331t`](../../../captures/omada_sm331t/backup.json)
