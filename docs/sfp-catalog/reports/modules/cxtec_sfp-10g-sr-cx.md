# Module: CXtec `SFP-10G-SR-CX`

> Auto-generated from `db/modules/cxtec_sfp-10g-sr-cx.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Module ID:** `cxtec_sfp-10g-sr-cx`
- **Chipset:** [Optical (SFF-8472 + DOM) `SFF-8472 Optical w/ Live DOM`](../chipsets/optical_sff8472_dom.md) (`N/A (850 nm single-rate 10GBASE-SR)`)
- **PHY Firmware:** `SFF-8472 rev 0x03 (internally calibrated DOM)`
- **Form Factor / Media / Reach:** `SFP+` / `fiber` / `300 m`
- **Bench Unit Status:** `active` (last tested `2026-12-07`)

## Quirks & Warnings

- **ℹ️ INFO:** Wide industrial-grade DOM temperature thresholds: [-40, +105] C alarm / [-35, +100] C warn, and wide RX Low threshold (-21.02 dBm alarm / -20.00 dBm warn).
- **ℹ️ INFO:** Cisco compatibility coding in A2h upper page (bytes 128..255) mirrors the official Cisco SFP-10G-SR CLEI/PID block ('COUIA8NCAA10-2415-03V03 ... SFP-10G-SR'), plus a Cisco vendor-specific signature block in A0h bytes 96..127.
- **ℹ️ INFO:** When TX_DIS (hardware or software) shuts off the laser, Bias drops to ~0.31 mA residual and module asserts TX Bias/Power Low alarm/warn flags (0x0500). When partner laser turns off, RX settles at a -23..-26 dBm ADC noise floor (still below -21 dBm RX Low Alarm, asserting RX_LOS=1 and 0x0040).

## Hardware, Bus & EEPROM Profile

| Field | Value |
|---|---|
| **A0h Vendor / Part / Rev** | `CXTEC` / `SFP-10G-SR-CX` / `B2` |
| **A0h Serial / Date / OUI** | `CXT131A51594` / `150603` / `00:00:00` |
| **I2C Addresses** | `0x50`, `0x51` |
| **Live A2h DOM** | `yes` |
| **Management Protocol** | `sff8472_i2c` @ `0x50/0x51` (0.5–1 ms) |
| **RollBall Config** | `n/a` |
| **Management MCU** | Internal SFF-8472 DDM controller |
| **Thermals** | Idle die: `22.1 °C`, 10G die: `—`, 10G DOM: `22.8 °C`, Vcc: `3.34 V` |
| **`TX_DIS` Pin** | Shuts off 850 nm VCSEL cleanly (Bias 5.26 -> 0.31 mA, TX -3.18 -> -40.00 dBm, st110=0x80, al/wn=0x0500 TX Bias/Pwr Low; partner Cisco RX plunges -3.27 -> -40.00 dBm & RX_LOS 0->1). Soft TX_DIS (A2h byte 110 bit 6) verified identical (Bias 0.32 mA, TX -40.00 dBm, st110=0x40, al/wn=0x0500). |
| **`RS0` / `RS1` Pins** | Single-rate 10GBASE-SR: RS0=1/RS1=1 echoes cleanly in st110=0x30 with no change to VCSEL bias or TX power (5.23 mA / -3.24 dBm). |
| **`RX_LOS` / `TX_FAULT`** | RX_LOS: 0 when receiving -2.52 dBm from Cisco SFP-10G-SR; flips to 1 when Cisco TX_DIS=1 (RX drops to -23.28..-26.20 dBm noise floor, al/wn=0x0040).; TX_FAULT: 0 (normal). |

## Effective Test Capabilities (Inherited from Chipset + Overrides)

| Capability | Status | How to Run | Notes |
|---|---|---|---|
| **Copper Speeds & AN Forcing** | ❌ Unsupported by silicon | — | Optical transceiver (no copper PHY). |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ⚠️ Partial / limited | `/usr/bin/python3 host/sfp_lab.py cmd gpio rs 1 0  # RS0=1 high-rate (10G) vs RS0=0 low-rate (1G) on dual-rate optics` | Direct optical SerDes passthrough; dual-rate modules (e.g. Intel FTLX8571D3BCV-IT) switch laser/RX bandwidth between 1G and 10G via RS0. |
| **Internal Die Temp Sensor** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py optical-dom` | Live internally-calibrated SFF-8472 temperature sensor. |
| **Active-Link SNR / Skew / Swap** | ❌ Unsupported by silicon | — | Copper-only metric; optical link health is measured via RX optical power (dBm) and RX_LOS. |
| **Active-Link Cable Length** | ❌ Unsupported by silicon | — | Optical SFP/SFP+ does not measure fiber length. |
| **LDPC / PCS BER & Histogram** | ❌ Unsupported by silicon | — | Optical transceiver has no internal copper LDPC/PCS. |
| **Basic TDR / VCT (Fault + Dist)** | ❌ Unsupported by silicon | — | Electrical TDR is copper-only (fiber uses OTDR). |
| **Extended Raw-Waveform TDR** | ❌ Unsupported by silicon | — | Copper-only. |
| **RF Tone Gen & Power Detector** | ❌ Unsupported by silicon | — | Copper-only. |
| **4-Pair Noise PSD** | ❌ Unsupported by silicon | — | Copper-only. |
| **Copper Wire-Speed PktGen** | ❌ Unsupported by silicon | — | No internal Ethernet packet generator. |
| **Copper Hardware PktChk / FCS** | ❌ Unsupported by silicon | — | No internal Ethernet packet checker. |
| **Copper Deep Line Loopback** | ❌ Unsupported by silicon | — | Optical fiber loopbacks require a physical LC fiber loopback plug. |
| **Host SerDes Loopback** | ❌ Unsupported by silicon | — | Standard SFF-8472 optical modules do not expose internal SerDes loopback. |
| **Optical SFF-8472 DOM** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py optical-dom`<br>`/usr/bin/python3 host/sfp_lab.py optical-dom --json captures/optical_dom.json` | Verified live: TX/RX power (dBm & mW), laser bias (mA), Vcc, Temp, alarm/warning thresholds & flags, hardware TX_DIS, and software Soft TX_DIS (byte 110 bit 6). |

## Bench Log & Artifacts

- **Tested Link Partners:** Cisco SFP-10G-SR (CISCO-AVAGO SFBR-709SMZ-CS1, 850 nm fiber patch)
- **Highlights:** Full SFF-8472 DOM, hardware & soft TX_DIS, RS0/RS1 echo (single-rate), and bidirectional optical link verified live with Cisco SFP-10G-SR (0.09 dB CXtec->Cisco and 0.27 dB Cisco->CXtec patch loss).
- **Backup Directory:** [`backups/cxtec_sfp-10g-sr-cx_initial`](../../../backups/cxtec_sfp-10g-sr-cx_initial/backup.json)
