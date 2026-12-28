# Module: XZSNET `XZS-SFP1G-T (rev FG02)`

> Auto-generated from `db/modules/xzsnet_xzs-sfp1g-t.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Module ID:** `xzsnet_xzs-sfp1g-t`
- **Chipset:** [Unknown (Opaque 1G Copper) `1000BASE-T SFP (No I2C PHY Access)`](../chipsets/opaque_1g_copper_no_i2c.md) (`N/A (no I2C PHY)`)
- **PHY Firmware:** `unknown (not exposed on I2C)`
- **Form Factor / Media / Reach:** `SFP` / `copper` / `100 m`
- **Bench Unit Status:** `active` (last tested `2026-12-15`)

## Quirks & Warnings

- **⚠️ WARNING:** No I2C PHY interface at 0x56 (and no RollBall): completely opaque to I2C diagnostics.
- **ℹ️ INFO:** A2h lower (0x51[0..63]) stores a Huawei compatibility BOM/serial block ('210231a562x089004456' + date '20080923' + signature + 0xEFCDBAFE trailer) in a raw 24C08 EEPROM with diag_mon_type=0x00 (no DOM).
- **ℹ️ INFO:** Partner AQR113C observed copper Auto-Negotiation FLPs/next-pages (7.0001=0x0049, 7.C800=0x0005 -> 1G negotiated) ~3.5-4.0s after XZSNET power-on, though link did not hold UP on the standalone bench (likely 1000BASE-X mode requiring host SerDes or longer 1G training).

## Hardware, Bus & EEPROM Profile

| Field | Value |
|---|---|
| **A0h Vendor / Part / Rev** | `XZSNET` / `XZS-SFP1G-T` / `FG02` |
| **A0h Serial / Date / OUI** | `C26Y41WS63299` / `261014` / `00:00:00` |
| **I2C Addresses** | `0x50`, `0x51`, `0x52`, `0x53`, `0x58`, `0x59`, `0x5A`, `0x5B` |
| **Live A2h DOM** | `no` |
| **Management Protocol** | `none` @ `None` (—) |
| **RollBall Config** | `n/a` |
| **Management MCU** | none (raw 24C08 EEPROM at 0x50..0x53 + ID page 0x58..0x5B; copper PHY not wired to I2C) |
| **Thermals** | Idle die: `—`, 10G die: `—`, 10G DOM: `—`, Vcc: `—` |
| **`TX_DIS` Pin** | Kept at 0; TX_DIS=1 dropped partner AQR113C page-rx activity (7.0001 0x0048 -> 0x0008). |
| **`RS0` / `RS1` Pins** | Kept at 0, 0. |
| **`RX_LOS` / `TX_FAULT`** | RX_LOS: 1 (asserted on standalone bench with no active link).; TX_FAULT: 0 (normal). |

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

- **Tested Link Partners:** 10Gtek ASF-10G2-T (AQR113C)
- **Highlights:** Identified as an opaque 1G copper SFP (raw 24C08 EEPROM only at 0x50..0x53 + ID page 0x58..0x5B, no 0x56 PHY) carrying a Huawei 210231a562 compatibility block in A2h; confirmed 1G copper AN activity against AQR113C (7.C800=0x0005) and TX_DIS shutoff.
- **Backup Directory:** [`captures/xzsnet_xzs-sfp1g-t`](../../../captures/xzsnet_xzs-sfp1g-t/backup.json)
