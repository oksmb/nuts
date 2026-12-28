# Chipset: Optical (SFF-8472 Basic) `SFF-8472 Optical (No DOM)`

> Auto-generated from `db/chipsets/optical_sff8472_nodom.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Chipset ID:** `optical_sff8472_nodom`
- **Family:** Legacy Optical SFP (0x50 A0h EEPROM only)
- **PHY ID:** `N/A (optical)` (mask `N/A`)
- **Supported Speeds:** `1G`
- **Process / Power:** Optical 1G VCSEL/FP + TIA (~0.4-0.7 W, cool)
- **Linux Driver:** `drivers/net/phy/sfp.c (ethtool -m)`
- **Nuts Verdict:** 🔵 1G Reference

## Summary

Legacy non-DOM optical SFP transceivers (A0h 0x50 EEPROM only; no A2h 0x51 DDM telemetry). Provide A0h identification, hardware TX_DIS laser shutoff, and hardware RX_LOS optical signal detect.

## Test & Capability Matrix (How to Run)

| Capability | Status | How to Run / Recipe | Key Registers | Notes |
|---|---|---|---|---|
| **Copper Speeds & AN Forcing** | ❌ Unsupported by silicon | — | — | Optical transceiver. |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ❌ Unsupported by silicon | — | — | Fixed-rate 1000BASE-X optical passthrough. |
| **Internal Die Temp Sensor** | ❌ Unsupported by silicon | — | — | No A2h DOM implemented. |
| **Active-Link SNR / Skew / Swap** | ❌ Unsupported by silicon | — | — | Optical transceiver. |
| **Active-Link Cable Length** | ❌ Unsupported by silicon | — | — | Optical transceiver. |
| **LDPC / PCS BER & Histogram** | ❌ Unsupported by silicon | — | — | Optical transceiver. |
| **Basic TDR / VCT (Fault + Dist)** | ❌ Unsupported by silicon | — | — | Optical transceiver. |
| **Extended Raw-Waveform TDR** | ❌ Unsupported by silicon | — | — | Optical transceiver. |
| **RF Tone Gen & Power Detector** | ❌ Unsupported by silicon | — | — | Optical transceiver. |
| **4-Pair Noise PSD** | ❌ Unsupported by silicon | — | — | Optical transceiver. |
| **Copper Wire-Speed PktGen** | ❌ Unsupported by silicon | — | — | Optical transceiver. |
| **Copper Hardware PktChk / FCS** | ❌ Unsupported by silicon | — | — | Optical transceiver. |
| **Copper Deep Line Loopback** | ❌ Unsupported by silicon | — | — | Optical transceiver. |
| **Host SerDes Loopback** | ❌ Unsupported by silicon | — | — | Optical transceiver. |
| **Optical SFF-8472 DOM** | ⚠️ Partial / limited | `/usr/bin/python3 host/sfp_lab.py optical-dom`<br>`/usr/bin/python3 host/sfp_lab.py cmd gpio txdis 1` | `0x50 (A0h ID, wavelength, compliance, reach)`<br>`SFP pins TX_DIS & RX_LOS` | No A2h DOM (Temp/Vcc/Bias/Power); supports A0h identification, hardware TX_DIS laser shutoff, and hardware RX_LOS optical signal detection. |

## Chipset Quirks & Notes

- Only responds at I2C 0x50 (A0h EEPROM); 0x51 (A2h) is absent.
- Can still verify optical TX power indirectly by patching into a DOM-capable optical module at the same wavelength.

## Tested Modules Using This Chipset

| Module | Part Number | Bus & Latency | Temp @ 10G | Status |
|---|---|---|---|---|
| [AMC Optics (OEM) GLC-SX-MM-AMC (EEPROM: GLC-SX-MM-A rev 2.0)](../modules/amc_glc-sx-mm-amc.md) | `GLC-SX-MM-AMC (EEPROM: GLC-SX-MM-A rev 2.0)` | `eeprom_only` (0.5–1 ms) | — | `active` |
| [CXtec (Avago OEM) GLC-SX-MM-CX (rev B2)](../modules/cxtec_glc-sx-mm-cx.md) | `GLC-SX-MM-CX (rev B2)` | `eeprom_only` (0.5–1 ms) | — | `active` |
