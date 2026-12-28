# Module: CXtec (Avago OUI, Hidden-DOM HW) `GLC-SX-MM-CX (rev B2, 2015 DOM variant)`

> Auto-generated from `db/modules/cxtec_glc-sx-mm-cx_hidden-dom.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Module ID:** `cxtec_glc-sx-mm-cx_hidden-dom`
- **Chipset:** [Optical (SFF-8472 + DOM) `SFF-8472 Optical w/ Live DOM`](../chipsets/optical_sff8472_dom.md) (`N/A (850 nm 1000BASE-SX with hidden live A2h DOM)`)
- **PHY Firmware:** `A0h diag_mon_type=0x00 (spoofed non-DOM), live SFF-8472 DDM at 0x51`
- **Form Factor / Media / Reach:** `SFP` / `fiber` / `550 m`
- **Bench Unit Status:** `active` (last tested `2026-12-07`)

## Quirks & Warnings

- **ℹ️ INFO:** Same label/part/rev ('CXTEC GLC-SX-MM-CX rev B2') as SN CXT1DE494968 (2016, 0x50-only), but completely different internal hardware: this 2015 unit has a full live SFF-8472 DDM controller at 0x51 with industrial temp thresholds [-40, +100] C, deliberately hidden by A0h[92]=0x00 to mimic a non-DOM Cisco GLC-SX-MM.
- **ℹ️ INFO:** AC-coupled / OMA RX_LOS detector: hardware RX_LOS pin and st110 bit 1 stay 1 when receiving -7.27 dBm of unmodulated CW light, even though live A2h DOM accurately reports -7.27 dBm (al/wn=0x0000) and drops to -40.00 dBm (al/wn=0x0040) when peer TX_DIS=1.
- **ℹ️ INFO:** A0h upper page (bytes 128..255) carries Cisco 1G CLEI/PID coding ('CNUIAFJAAC30-1301-04V04 ... GLC-SX-MM').

## Hardware, Bus & EEPROM Profile

| Field | Value |
|---|---|
| **A0h Vendor / Part / Rev** | `CXTEC` / `GLC-SX-MM-CX` / `B2` |
| **A0h Serial / Date / OUI** | `CXT145482569` / `150701` / `00:17:6a` |
| **I2C Addresses** | `0x50`, `0x51` |
| **Live A2h DOM** | `yes` |
| **Management Protocol** | `sff8472_i2c` @ `0x50/0x51` (0.5–1 ms) |
| **RollBall Config** | `n/a` |
| **Management MCU** | Internal SFF-8472 DDM controller (hidden by A0h[92]=0x00) |
| **Thermals** | Idle die: `13.8 °C`, 10G die: `—`, 10G DOM: `16.1 °C`, Vcc: `3.277 V` |
| **`TX_DIS` Pin** | Hardware TX_DIS cleanly shuts off laser (Bias 5.00 -> 0.00 mA, TX -6.73 -> -40.00 dBm, st110=0x82, al/wn=0x0500). Soft TX_DIS (A2h[110]=0x40) also disables laser (Bias 0.00 mA, TX -40.00 dBm) but triggers a transient ADC glitch (RX spikes to +6.35 dBm, st110=0x46 TX_FAULT bit set) until cleared. |
| **`RS0` / `RS1` Pins** | Not used (fixed 1G 1000BASE-SX). |
| **`RX_LOS` / `TX_FAULT`** | RX_LOS: AC-coupled / OMA LOS detector: stays RX_LOS=1 (st110=0x02) under unmodulated CW light from AMC Optics even while live A2h photodiode reads -7.27 dBm (al/wn=0x0000); drops to -40.00 dBm with al/wn=0x0040 when AMC TX_DIS=1.; TX_FAULT: 0 (normal; bit 2 of A2h[110] transiently flickers only during undocumented soft TX_DIS write). |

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
| **Optical SFF-8472 DOM** | ⚠️ Partial / limited *(module override)* | `/usr/bin/python3 host/sfp_lab.py optical-dom`<br>`/usr/bin/python3 host/sfp_lab.py optical-dom --json captures/optical_dom.json` | Hidden DOM: A0h[92]=0x00 tells standard SFF-8472 hosts DOM is absent, yet 0x51 serves live calibrated Temp/Vcc/Bias/TX/RX DOM and alarms. Undocumented soft TX_DIS (A2h[110]=0x40) disables the laser but causes a transient bogus +6.35 dBm RX reading and sets st110 bit 2 (TX_FAULT) until cleared. |

## Bench Log & Artifacts

- **Tested Link Partners:** AMC Optics GLC-SX-MM-AMC (850 nm fiber patch)
- **Highlights:** Discovered hidden live SFF-8472 DOM at 0x51 despite A0h[92]=0x00! Used its live photodiode (-7.27 dBm -> -40.00 dBm on peer TX_DIS) to prove the AMC Optics laser is alive and uncover AC-coupled/OMA RX_LOS behavior under unmodulated CW light.
- **Backup Directory:** [`backups/cxtec_glc-sx-mm-cx_cxt145482569_initial`](../../../backups/cxtec_glc-sx-mm-cx_cxt145482569_initial/backup.json)
