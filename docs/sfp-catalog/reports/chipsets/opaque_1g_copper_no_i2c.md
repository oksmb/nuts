# Chipset: Unknown (Opaque 1G Copper) `1000BASE-T SFP (No I2C PHY Access)`

> Auto-generated from `db/chipsets/opaque_1g_copper_no_i2c.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Chipset ID:** `opaque_1g_copper_no_i2c`
- **Family:** Opaque 1G Copper SFP (EEPROM-only on I2C)
- **PHY ID:** `N/A (not exposed on I2C)` (mask `N/A`)
- **Supported Speeds:** `1G`
- **Process / Power:** 1G copper PHY (~0.7-1.0 W, cool)
- **Linux Driver:** `drivers/net/phy/sfp.c (EEPROM only; PHY unmanageable via I2C)`
- **Nuts Verdict:** ⛔ Not Recommended

## Summary

1G copper SFP modules whose internal PHY is not wired to the SFP I2C bus (no 0x56 C22 bridge, no RollBall). Only an external 24Cxx EEPROM is visible on I2C, making PHY diagnostics, TDR, SNR, and register-level link control impossible over I2C.

## Test & Capability Matrix (How to Run)

| Capability | Status | How to Run / Recipe | Key Registers | Notes |
|---|---|---|---|---|
| **Copper Speeds & AN Forcing** | ⚠️ Partial / limited | — | — | Hardware-strapped 1000BASE-T / 1000BASE-X media conversion; no I2C speed control. |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ❌ Unsupported by silicon | — | — | No I2C access to PHY. |
| **Internal Die Temp Sensor** | ❌ Unsupported by silicon | — | — | No live DOM or PHY temp sensor. |
| **Active-Link SNR / Skew / Swap** | ❌ Unsupported by silicon | — | — | No I2C access to PHY. |
| **Active-Link Cable Length** | ❌ Unsupported by silicon | — | — | No I2C access to PHY. |
| **LDPC / PCS BER & Histogram** | ❌ Unsupported by silicon | — | — | 1G copper PHY, no I2C access. |
| **Basic TDR / VCT (Fault + Dist)** | ❌ Unsupported by silicon | — | — | No I2C access to PHY. |
| **Extended Raw-Waveform TDR** | ❌ Unsupported by silicon | — | — | No I2C access to PHY. |
| **RF Tone Gen & Power Detector** | ❌ Unsupported by silicon | — | — | No I2C access to PHY. |
| **4-Pair Noise PSD** | ❌ Unsupported by silicon | — | — | No I2C access to PHY. |
| **Copper Wire-Speed PktGen** | ❌ Unsupported by silicon | — | — | No I2C access to PHY. |
| **Copper Hardware PktChk / FCS** | ❌ Unsupported by silicon | — | — | No I2C access to PHY. |
| **Copper Deep Line Loopback** | ❌ Unsupported by silicon | — | — | No I2C access to PHY. |
| **Host SerDes Loopback** | ❌ Unsupported by silicon | — | — | No I2C access to PHY. |
| **Optical SFF-8472 DOM** | ❌ Unsupported by silicon | — | — | Copper SFP (some variants spoof static optical DOM bytes in raw 24C08 EEPROM at 0x51). |

## Chipset Quirks & Notes

- No I2C PHY at 0x56 and no RollBall bridge at 0x51; only a raw 24C08 EEPROM (0x50..0x53, often with ID page at 0x58..0x5B) is present on I2C.
- Some units enforce 1000BASE-X link-pass-through, dropping the copper side after ~1s if no host optical/SerDes carrier is present.

## Tested Modules Using This Chipset

| Module | Part Number | Bus & Latency | Temp @ 10G | Status |
|---|---|---|---|---|
| [Baudcom BDTR-GB-P1RC (rev A)](../modules/baudcom_bdtr-gb-p1rc.md) | `BDTR-GB-P1RC (rev A)` | `none` (—) | — | `active` |
| [TP-Link Omada SM331T(UN) v3.6](../modules/omada_sm331t.md) | `SM331T(UN) v3.6` | `none` (0.5–1 ms) | — | `active` |
| [XZSNET XZS-SFP1G-T (rev FG02)](../modules/xzsnet_xzs-sfp1g-t.md) | `XZS-SFP1G-T (rev FG02)` | `none` (—) | — | `active` |
