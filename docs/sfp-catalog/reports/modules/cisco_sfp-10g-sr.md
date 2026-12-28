# Module: Cisco (Avago OEM) `SFP-10G-SR (SFBR-709SMZ-CS1)`

> Auto-generated from `db/modules/cisco_sfp-10g-sr.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Module ID:** `cisco_sfp-10g-sr`
- **Chipset:** [Optical (SFF-8472 + DOM) `SFF-8472 Optical w/ Live DOM`](../chipsets/optical_sff8472_dom.md) (`N/A (850 nm single-rate 10GBASE-SR)`)
- **PHY Firmware:** `SFF-8472 rev 0x03 (internally calibrated DOM)`
- **Form Factor / Media / Reach:** `SFP+` / `fiber` / `300 m`
- **Bench Unit Status:** `active` (last tested `2026-12-07`)

## Quirks & Warnings

- **ℹ️ INFO:** Clean alarm suppression during TX_DIS: unlike Intel and CXtec modules (which raise 0x0500 TX Bias/Power Low alarms when disabled), Cisco-Avago suppresses TX alarm/warn flags (al/wn stays 0x0000) while either hardware or soft TX_DIS is asserted.
- **ℹ️ INFO:** Commercial temperature thresholds [-5, +75] C alarm / [0, +70] C warn; bias alarm and warn thresholds are intentionally identical ([2.5, 10.5] mA). A2h upper page carries Cisco CLEI/PID 'COUIA8NCAA10-2415-03V03 ... SFP-10G-SR'.
- **ℹ️ INFO:** Internal temp reading (~15.9-16.4 C on a cool bench) is ~6 C lower than the adjacent CXtec module (~22.1-22.8 C), likely slight sensor offset / lower idle dissipation.

## Hardware, Bus & EEPROM Profile

| Field | Value |
|---|---|
| **A0h Vendor / Part / Rev** | `CISCO-AVAGO` / `SFBR-709SMZ-CS1` / `G4.1` |
| **A0h Serial / Date / OUI** | `AVD1731A612` / `130804` / `00:17:6a` |
| **I2C Addresses** | `0x50`, `0x51` |
| **Live A2h DOM** | `yes` |
| **Management Protocol** | `sff8472_i2c` @ `0x50/0x51` (0.5–1 ms) |
| **RollBall Config** | `n/a` |
| **Management MCU** | Avago internal SFF-8472 DDM controller |
| **Thermals** | Idle die: `15.9 °C`, 10G die: `—`, 10G DOM: `16.4 °C`, Vcc: `3.285 V` |
| **`TX_DIS` Pin** | Shuts off 850 nm VCSEL cleanly to exact zero (Bias 5.57 -> 0.00 mA, TX -2.25 -> -40.00 dBm, st110=0x80, al/wn=0x0000 suppressed; partner CXtec RX drops -2.52 -> -23.28 dBm & RX_LOS 0->1). Soft TX_DIS (A2h byte 110 bit 6) verified identical (Bias 0.00 mA, TX -40.00 dBm, st110=0x40, al/wn=0x0000). |
| **`RS0` / `RS1` Pins** | Single-rate 10GBASE-SR: RS0=1/RS1=1 echoes cleanly in st110=0x30 with no change to VCSEL bias or TX power (5.57 mA / -2.24 dBm). |
| **`RX_LOS` / `TX_FAULT`** | RX_LOS: 0 when receiving -3.27 dBm from CXtec SFP-10G-SR-CX; flips to 1 when CXtec TX_DIS=1 (RX plunges cleanly to -40.00 dBm).; TX_FAULT: 0 (normal). |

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

- **Tested Link Partners:** CXtec SFP-10G-SR-CX (850 nm fiber patch)
- **Highlights:** Full SFF-8472 DOM, hardware & soft TX_DIS (with clean alarm suppression), RS0/RS1 echo (single-rate), and bidirectional optical link verified live with CXtec SFP-10G-SR-CX (0.27 dB Cisco->CXtec and 0.09 dB CXtec->Cisco patch loss).
- **Backup Directory:** [`backups/cisco_sfp-10g-sr_initial`](../../../backups/cisco_sfp-10g-sr_initial/backup.json)
