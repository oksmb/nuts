# Module: Intel (Finisar OEM) `FTLX8571D3BCV-IT`

> Auto-generated from `db/modules/intel_ftlx8571d3bcv-it.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Module ID:** `intel_ftlx8571d3bcv-it`
- **Chipset:** [Optical (SFF-8472 + DOM) `SFF-8472 Optical w/ Live DOM`](../chipsets/optical_sff8472_dom.md) (`N/A (850 nm dual-rate 10GBASE-SR / 1000BASE-SX)`)
- **PHY Firmware:** `SFF-8472 rev 0x05 (internally calibrated DOM)`
- **Form Factor / Media / Reach:** `SFP+` / `fiber` / `300 m`
- **Bench Unit Status:** `active` (last tested `2026-12-07`)

## Quirks & Warnings

- **ℹ️ INFO:** Dual-rate 10GBASE-SR (300m OM3 / 80m OM2) & 1000BASE-SX (850 nm): RS0=1 bumps VCSEL bias from ~4.2 mA (-4.3 dBm) to ~6.4 mA (-2.2 dBm) for 10G mode.
- **ℹ️ INFO:** Both hardware TX_DIS pin and I2C Soft TX_DIS (A2h byte 110 bit 6) cleanly extinguish the laser and assert TX Bias/Power Low alarm/warn flags (0x0500).
- **ℹ️ INFO:** Internal temp sensor started at 8.6 C on cold boot and settled to ~18.3 C within ~30 s (likely slight cold-bench offset; still well inside [-13, +78] C thresholds).

## Hardware, Bus & EEPROM Profile

| Field | Value |
|---|---|
| **A0h Vendor / Part / Rev** | `Intel Corp` / `FTLX8571D3BCV-IT` / `A` |
| **A0h Serial / Date / OUI** | `AMM0985` / `120522` / `00:1b:21` |
| **I2C Addresses** | `0x50`, `0x51` |
| **Live A2h DOM** | `yes` |
| **Management Protocol** | `sff8472_i2c` @ `0x50/0x51` (0.5–1 ms) |
| **RollBall Config** | `n/a` |
| **Management MCU** | Finisar internal SFF-8472 DDM controller |
| **Thermals** | Idle die: `18.2 °C`, 10G die: `—`, 10G DOM: `18.5 °C`, Vcc: `3.313 V` |
| **`TX_DIS` Pin** | Shuts off 850 nm VCSEL laser cleanly (Bias 4.02 -> 0.00 mA, TX -4.57 -> -16.11 dBm, st110=0x80, far-end RX_LOS 0->1). Soft TX_DIS (A2h byte 110 bit 6) also verified working! |
| **`RS0` / `RS1` Pins** | Dual-rate switching verified live! RS0=0 (1G mode): Bias 4.21 mA, TX -4.33 dBm; RS0=1 (10G mode): Bias 6.40 mA, TX -2.24 dBm (+2.1 dB!), st110 reflects RS0 (bit 4) and RS1 (bit 5). |
| **`RX_LOS` / `TX_FAULT`** | RX_LOS: 0 when receiving -5.03 dBm 850 nm from CXtec; flips to 1 when CXtec TX_DIS=1 (RX plunges to -40.00 dBm, al/wn=0x0040).; TX_FAULT: 0 (normal). |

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

- **Tested Link Partners:** CXtec GLC-SX-MM-CX (850 nm fiber patch)
- **Highlights:** Full SFF-8472 DOM, alarm/warn thresholds, hardware & soft TX_DIS, cross-fiber RX_LOS/RX-power drop (-5.03 -> -40.00 dBm), and dual-rate RS0 laser bias/power shift all verified live.
- **Backup Directory:** [`backups/intel_ftlx8571d3bcv_initial`](../../../backups/intel_ftlx8571d3bcv_initial/backup.json)
