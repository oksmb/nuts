# Module: AMC Optics (OEM) `GLC-SX-MM-AMC (EEPROM: GLC-SX-MM-A rev 2.0)`

> Auto-generated from `db/modules/amc_glc-sx-mm-amc.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Module ID:** `amc_glc-sx-mm-amc`
- **Chipset:** [Optical (SFF-8472 Basic) `SFF-8472 Optical (No DOM)`](../chipsets/optical_sff8472_nodom.md) (`N/A (850 nm 1000BASE-SX)`)
- **PHY Firmware:** `A0h EEPROM only (raw 1 KB AT24C08 across 0x50-0x53; no DOM)`
- **Form Factor / Media / Reach:** `SFP` / `fiber` / `550 m`
- **Bench Unit Status:** `active` (last tested `2026-12-07`)

## Quirks & Warnings

- **⚠️ WARNING:** Raw writable 1 KB (AT24C08-style) EEPROM responds across 4 I2C addresses (0x50, 0x51, 0x52, 0x53) with 0x51..0x53 blank 0xFF except 0x51[7B..7F]='XXXX\x00'. Never write A2h page-select (0x51[0x7F]) or RollBall unlock to a raw EEPROM (guarded in sfp_lab.py backup).
- **ℹ️ INFO:** AC-coupled / OMA RX_LOS detector: stays RX_LOS=1 when receiving steady unmodulated CW light (-6.73 dBm) from a board without an active SERDES TX stream. Optical transmitter is 100% healthy (~-7.0 dBm TX / -7.27 dBm received across short patch).
- **ℹ️ INFO:** A0h upper page (bytes 128..255) carries Cisco 1G CLEI/PID compatibility coding ('CNUIAFJAAC30-1301-04V04 ... GLC-SX-MM') plus Cisco vendor-specific bytes 96..127.

## Hardware, Bus & EEPROM Profile

| Field | Value |
|---|---|
| **A0h Vendor / Part / Rev** | `OEM` / `GLC-SX-MM-A` / `2.0` |
| **A0h Serial / Date / OUI** | `EA411015230` / `150327` / `00:00:00` |
| **I2C Addresses** | `0x50`, `0x51`, `0x52`, `0x53` |
| **Live A2h DOM** | `no` |
| **Management Protocol** | `eeprom_only` @ `0x50-0x53` (0.5–1 ms) |
| **RollBall Config** | `n/a` |
| **Management MCU** | none (raw 1 KB AT24C08-style EEPROM spanning 0x50..0x53) |
| **Thermals** | Idle die: `—`, 10G die: `—`, 10G DOM: `—`, Vcc: `—` |
| **`TX_DIS` Pin** | Verified live! Laser output measured at -7.27..-7.32 dBm at the far end (CXtec CXT145482569 hidden DOM photodiode); asserting AMC TX_DIS=1 drops far-end RX cleanly to -40.00 dBm (0.0001 mW) and returns to -7.27 dBm on TX_DIS=0. |
| **`RS0` / `RS1` Pins** | Not used (fixed 1G 1000BASE-SX; RS=1,1 has no effect on TX power). |
| **`RX_LOS` / `TX_FAULT`** | RX_LOS: Remains 1 under unmodulated CW 850 nm light (-6.73 dBm from CXtec peer): uses an AC-coupled / OMA (Optical Modulation Amplitude) LOS detector that requires high-speed TD+/TD- SERDES modulation to clear RX_LOS.; TX_FAULT: 0 (normal). |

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

- **Tested Link Partners:** CXtec GLC-SX-MM-CX (SN CXT145482569, 850 nm fiber patch)
- **Highlights:** Confirmed live 850 nm laser (~-7.27 dBm received at peer) and working TX_DIS shutoff (-7.27 -> -40.00 dBm) via partner hidden DOM; discovered 4-bank raw AT24C08 EEPROM (0x50..0x53) and AC-coupled/OMA RX_LOS behavior under CW light.
- **Backup Directory:** [`backups/amc_glc-sx-mm-amc_initial`](../../../backups/amc_glc-sx-mm-amc_initial/backup.json)
