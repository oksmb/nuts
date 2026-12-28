# Module: CXtec (Avago OEM) `GLC-SX-MM-CX (rev B2)`

> Auto-generated from `db/modules/cxtec_glc-sx-mm-cx.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Module ID:** `cxtec_glc-sx-mm-cx`
- **Chipset:** [Optical (SFF-8472 Basic) `SFF-8472 Optical (No DOM)`](../chipsets/optical_sff8472_nodom.md) (`N/A (850 nm 1000BASE-SX)`)
- **PHY Firmware:** `A0h EEPROM only (no A2h DOM)`
- **Form Factor / Media / Reach:** `SFP` / `fiber` / `550 m`
- **Bench Unit Status:** `active` (last tested `2026-12-07`)

## Quirks & Warnings

- **ℹ️ INFO:** I2C 0x50 only (no A2h DOM); laser output power verified indirectly at -5.02 dBm (minus short patch loss) via Intel FTLX8571D3BCV-IT receiver.

## Hardware, Bus & EEPROM Profile

| Field | Value |
|---|---|
| **A0h Vendor / Part / Rev** | `CXTEC` / `GLC-SX-MM-CX` / `B2` |
| **A0h Serial / Date / OUI** | `CXT1DE494968` / `160223` / `00:17:6a` |
| **I2C Addresses** | `0x50` |
| **Live A2h DOM** | `no` |
| **Management Protocol** | `eeprom_only` @ `0x50` (0.5–1 ms) |
| **RollBall Config** | `n/a` |
| **Management MCU** | none (256-byte A0h EEPROM only; Avago OUI 00:17:6a) |
| **Thermals** | Idle die: `—`, 10G die: `—`, 10G DOM: `—`, Vcc: `—` |
| **`TX_DIS` Pin** | Shuts off 850 nm laser cleanly (verified remotely via Intel FTLX8571D3BCV-IT: RX power dropped -5.03 -> -40.00 dBm and RX_LOS flipped 0->1). |
| **`RS0` / `RS1` Pins** | Not used (fixed 1G 1000BASE-SX). |
| **`RX_LOS` / `TX_FAULT`** | RX_LOS: 0 when receiving Intel 850 nm laser (-4.57 dBm); flips to 1 immediately when Intel hardware or soft TX_DIS is asserted.; TX_FAULT: 0 (normal). |

## Effective Test Capabilities (Inherited from Chipset + Overrides)

| Capability | Status | How to Run | Notes |
|---|---|---|---|
| **Copper Speeds & AN Forcing** | ❌ Unsupported by silicon | — | Optical transceiver. |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ❌ Unsupported by silicon | — | Fixed-rate 1000BASE-X optical passthrough. |
| **Internal Die Temp Sensor** | ❌ Unsupported by silicon | — | No A2h DOM implemented. |
| **Active-Link SNR / Skew / Swap** | ❌ Unsupported by silicon | — | Optical transceiver. |
| **Active-Link Cable Length** | ❌ Unsupported by silicon | — | Optical transceiver. |
| **LDPC / PCS BER & Histogram** | ❌ Unsupported by silicon | — | Optical transceiver. |
| **Basic TDR / VCT (Fault + Dist)** | ❌ Unsupported by silicon | — | Optical transceiver. |
| **Extended Raw-Waveform TDR** | ❌ Unsupported by silicon | — | Optical transceiver. |
| **RF Tone Gen & Power Detector** | ❌ Unsupported by silicon | — | Optical transceiver. |
| **4-Pair Noise PSD** | ❌ Unsupported by silicon | — | Optical transceiver. |
| **Copper Wire-Speed PktGen** | ❌ Unsupported by silicon | — | Optical transceiver. |
| **Copper Hardware PktChk / FCS** | ❌ Unsupported by silicon | — | Optical transceiver. |
| **Copper Deep Line Loopback** | ❌ Unsupported by silicon | — | Optical transceiver. |
| **Host SerDes Loopback** | ❌ Unsupported by silicon | — | Optical transceiver. |
| **Optical SFF-8472 DOM** | ⚠️ Partial / limited | `/usr/bin/python3 host/sfp_lab.py optical-dom`<br>`/usr/bin/python3 host/sfp_lab.py cmd gpio txdis 1` | No A2h DOM (Temp/Vcc/Bias/Power); supports A0h identification, hardware TX_DIS laser shutoff, and hardware RX_LOS optical signal detection. |

## Bench Log & Artifacts

- **Tested Link Partners:** Intel FTLX8571D3BCV-IT (850 nm fiber patch)
- **Highlights:** Verified A0h EEPROM (850 nm 1000BASE-SX, 550m OM2 / 270m OM1, Avago OUI), hardware TX_DIS laser shutoff, and RX_LOS optical detect across live 850 nm fiber patch.
- **Backup Directory:** [`backups/cxtec_glc-sx-mm-cx_initial`](../../../backups/cxtec_glc-sx-mm-cx_initial/backup.json)
