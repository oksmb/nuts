# Chipset: Optical (SFF-8472 + DOM) `SFF-8472 Optical w/ Live DOM`

> Auto-generated from `db/chipsets/optical_sff8472_dom.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Chipset ID:** `optical_sff8472_dom`
- **Family:** Optical SFP / SFP+ (850/1310/1550 nm with A2h DDM)
- **PHY ID:** `N/A (optical)` (mask `N/A`)
- **Supported Speeds:** `1G`, `10G`
- **Process / Power:** Optical VCSEL/DFB + TIA (~0.5-1.0 W, cool ~18-35 C)
- **Linux Driver:** `drivers/net/phy/sfp.c (ethtool -m)`
- **Nuts Verdict:** ✅ Secondary Candidate

## Summary

Optical SFP/SFP+ transceivers implementing SFF-8472 Digital Optical Monitoring (A2h 0x51). Provide live calibrated temperature, Vcc, TX laser bias current (mA), TX & RX optical power (mW/dBm), alarm/warning thresholds, hardware & soft TX_DIS laser control, and dual-rate RS0/RS1 switching.

## Test & Capability Matrix (How to Run)

| Capability | Status | How to Run / Recipe | Key Registers | Notes |
|---|---|---|---|---|
| **Copper Speeds & AN Forcing** | ❌ Unsupported by silicon | — | — | Optical transceiver (no copper PHY). |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ⚠️ Partial / limited | `/usr/bin/python3 host/sfp_lab.py cmd gpio rs 1 0  # RS0=1 high-rate (10G) vs RS0=0 low-rate (1G) on dual-rate optics` | `SFP pins RS0/RS1`<br>`A2h byte 110 bits 5:3 (soft/hw RS status)`<br>`A2h byte 118 (ext RS1)` | Direct optical SerDes passthrough; dual-rate modules (e.g. Intel FTLX8571D3BCV-IT) switch laser/RX bandwidth between 1G and 10G via RS0. |
| **Internal Die Temp Sensor** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py optical-dom` | `0x51 bytes 96..97 (signed int16 / 256.0 C)` | Live internally-calibrated SFF-8472 temperature sensor. |
| **Active-Link SNR / Skew / Swap** | ❌ Unsupported by silicon | — | — | Copper-only metric; optical link health is measured via RX optical power (dBm) and RX_LOS. |
| **Active-Link Cable Length** | ❌ Unsupported by silicon | — | — | Optical SFP/SFP+ does not measure fiber length. |
| **LDPC / PCS BER & Histogram** | ❌ Unsupported by silicon | — | — | Optical transceiver has no internal copper LDPC/PCS. |
| **Basic TDR / VCT (Fault + Dist)** | ❌ Unsupported by silicon | — | — | Electrical TDR is copper-only (fiber uses OTDR). |
| **Extended Raw-Waveform TDR** | ❌ Unsupported by silicon | — | — | Copper-only. |
| **RF Tone Gen & Power Detector** | ❌ Unsupported by silicon | — | — | Copper-only. |
| **4-Pair Noise PSD** | ❌ Unsupported by silicon | — | — | Copper-only. |
| **Copper Wire-Speed PktGen** | ❌ Unsupported by silicon | — | — | No internal Ethernet packet generator. |
| **Copper Hardware PktChk / FCS** | ❌ Unsupported by silicon | — | — | No internal Ethernet packet checker. |
| **Copper Deep Line Loopback** | ❌ Unsupported by silicon | — | — | Optical fiber loopbacks require a physical LC fiber loopback plug. |
| **Host SerDes Loopback** | ❌ Unsupported by silicon | — | — | Standard SFF-8472 optical modules do not expose internal SerDes loopback. |
| **Optical SFF-8472 DOM** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py optical-dom`<br>`/usr/bin/python3 host/sfp_lab.py optical-dom --json captures/optical_dom.json` | `0x50 (A0h ID, wavelength, compliance, reach)`<br>`0x51 bytes 0..39 (alarm/warn thresholds)`<br>`0x51 bytes 96..105 (Temp, Vcc, Bias, TX, RX)`<br>`0x51 bytes 110..118 (status, soft TX_DIS, flags)` | Verified live: TX/RX power (dBm & mW), laser bias (mA), Vcc, Temp, alarm/warning thresholds & flags, hardware TX_DIS, and software Soft TX_DIS (byte 110 bit 6). |

## Chipset Quirks & Notes

- Writing A2h byte 110 bit 6 (Soft TX_DIS) requires unlocking the sfplab write-guard ('unlock CONFIRM' -> write -> 'lock').
- When optical RX signal is absent (<=0.0001 mW), RX power reports -40.0 dBm floor and asserts both hardware RX_LOS pin and A2h RX_PWR_LOW alarm/warn flags.

## Tested Modules Using This Chipset

| Module | Part Number | Bus & Latency | Temp @ 10G | Status |
|---|---|---|---|---|
| [Cisco (Avago OEM) SFP-10G-SR (SFBR-709SMZ-CS1)](../modules/cisco_sfp-10g-sr.md) | `SFP-10G-SR (SFBR-709SMZ-CS1)` | `sff8472_i2c` (0.5–1 ms) | 15.9 °C idle / 16.4 °C DOM | `active` |
| [CXtec (Avago OUI, Hidden-DOM HW) GLC-SX-MM-CX (rev B2, 2015 DOM variant)](../modules/cxtec_glc-sx-mm-cx_hidden-dom.md) | `GLC-SX-MM-CX (rev B2, 2015 DOM variant)` | `sff8472_i2c` (0.5–1 ms) | 13.8 °C idle / 16.1 °C DOM | `active` |
| [CXtec SFP-10G-SR-CX](../modules/cxtec_sfp-10g-sr-cx.md) | `SFP-10G-SR-CX` | `sff8472_i2c` (0.5–1 ms) | 22.1 °C idle / 22.8 °C DOM | `active` |
| [Intel (Finisar OEM) FTLX8571D3BCV-IT](../modules/intel_ftlx8571d3bcv-it.md) | `FTLX8571D3BCV-IT` | `sff8472_i2c` (0.5–1 ms) | 18.2 °C idle / 18.5 °C DOM | `active` |
