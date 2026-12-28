# Module: Baudcom `BDTR-GB-P1RC (rev A)`

> Auto-generated from `db/modules/baudcom_bdtr-gb-p1rc.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Module ID:** `baudcom_bdtr-gb-p1rc`
- **Chipset:** [Unknown (Opaque 1G Copper) `1000BASE-T SFP (No I2C PHY Access)`](../chipsets/opaque_1g_copper_no_i2c.md) (`N/A (no I2C PHY)`)
- **PHY Firmware:** `unknown (not exposed on I2C)`
- **Form Factor / Media / Reach:** `SFP` / `copper` / `100 m`
- **Bench Unit Status:** `active` (last tested `2026-12-15`)

## Quirks & Warnings

- **⚠️ WARNING:** No I2C PHY interface at 0x56 (and no RollBall): completely opaque to I2C diagnostics.
- **ℹ️ INFO:** Spoofs an optical 1000BASE-SX module in its raw 24C08 EEPROM: A0h sets connector=0x07 (LC), compliance=1000BASE-SX, diag_mon_type=0x68, A2h upper carries a Cisco SFP-GE-S CLEI ('WOTRB9VBAA10-2626-01V01'), and A2h[96..105] holds frozen static fake optical DOM bytes (19.77 C, 3.312 V, 28.99 mA, 0.251 mW TX, 0.326 mW RX) that never change.
- **ℹ️ INFO:** Enforces 1000BASE-X link-pass-through on power-on: briefly sends copper FLPs (ANLPAR=0xC5E1, 1000BASE-T FD 0x4800) at t=3.0-4.0s and links up with partner 88E1111, then drops its copper transmitter ~0.5s later when no host SerDes carrier is present.

## Hardware, Bus & EEPROM Profile

| Field | Value |
|---|---|
| **A0h Vendor / Part / Rev** | `BAUDCOM` / `BDTR-GB-P1RC` / `A` |
| **A0h Serial / Date / OUI** | `20260909000479` / `260910` / `00:00:00` |
| **I2C Addresses** | `0x50`, `0x51`, `0x52`, `0x53`, `0x58`, `0x59`, `0x5A`, `0x5B` |
| **Live A2h DOM** | `no` |
| **Management Protocol** | `none` @ `None` (—) |
| **RollBall Config** | `n/a` |
| **Management MCU** | none (raw 24C08 EEPROM at 0x50..0x53 + ID page 0x58..0x5B; copper PHY not wired to I2C) |
| **Thermals** | Idle die: `—`, 10G die: `—`, 10G DOM: `—`, Vcc: `—` |
| **`TX_DIS` Pin** | No effect on copper link/rx_los observed when host SerDes is absent. |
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

- **Tested Link Partners:** 10Gtek ASF-GE-T (88E1111)
- **Highlights:** Identified as an opaque 1G copper SFP (raw 24C08 EEPROM only, no 0x56 PHY) that spoofs an optical Cisco SFP-GE-S with static fake DOM bytes in 0x51 and drops its copper link after ~1s without a live host 1000BASE-X carrier.
- **Backup Directory:** [`captures/baudcom_bdtr-gb-p1rc`](../../../captures/baudcom_bdtr-gb-p1rc/backup.json)
