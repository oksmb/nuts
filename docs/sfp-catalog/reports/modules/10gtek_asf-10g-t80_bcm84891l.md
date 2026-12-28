# Module: 10Gtek (OEM) `ASF-10G-T80 (80m)`

> Auto-generated from `db/modules/10gtek_asf-10g-t80_bcm84891l.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Module ID:** `10gtek_asf-10g-t80_bcm84891l`
- **Chipset:** [Broadcom `BCM84891L (Rev B0)`](../chipsets/broadcom_bcm84891l.md) (`0x35905081`)
- **PHY Firmware:** `1E.400F=0x8080, 1E.4010=0x3682, 1E.4011=0x0006, 1E.4012=0x8381, 1E.4013=0x8100`
- **Form Factor / Media / Reach:** `SFP+` / `copper` / `80 m`
- **Bench Unit Status:** `active` (last tested `2026-12-10`)

## Quirks & Warnings

- **🚨 CRITICAL:** SAME ODM 'V1x' / 'csww' MCU FAMILY AS WIITEK (Page 0x03 0xF5..0xFF = 'V13\xFF\xFF\x02\x00csww', ~86-376 ms RollBall latency)! Treat *.xx64 RollBall accesses as a potential bootloader landmine — sfp_lab.py now auto-arms block_reg_lo_64=True on ALL non-AQR RollBall PHYs (including Broadcom 0x3590).
- **ℹ️ INFO:** A2h DOM temp at 0x51 updates live (14.7 C idle -> 19.0 C 10G linked) but reads ~30-34 C below the true BCM84891L silicon die temp (46-55 C via CMD_GET_CURRENT_TEMP 1E.4005=0x8031) — likely PCB/MCU sensor or calibration offset. Vcc reads cleanly at 3.340 V.
- **ℹ️ INFO:** A2h Page 0x00/0x01 carries Cisco SFP-10G-SR compatibility CLEI/PID coding ('COUIA8NCAA10-2415-03V03 ... SFP-10G-SR') and A0h OUI 00:90:65 (Finisar). I2C 0x56 exposes a read-only byte-addressed shadow of MMD 1 (0x04=0x3590, 0x06=0x5081).

## Hardware, Bus & EEPROM Profile

| Field | Value |
|---|---|
| **A0h Vendor / Part / Rev** | `OEM` / `SFP-10G-T` / `02` |
| **A0h Serial / Date / OUI** | `CSY101Q43847` / `260330` / `00:90:65` |
| **I2C Addresses** | `0x50`, `0x51`, `0x56` |
| **Live A2h DOM** | `yes` |
| **Management Protocol** | `rollball` @ `0x51` (86–376 ms) |
| **RollBall Config** | `rb cfg 2000 500 1` |
| **Management MCU** | ODM 'V13' / 'csww' RollBall MCU (same slow ~124-376 ms bridge family as Wiitek 'V10') |
| **Thermals** | Idle die: `46 °C`, 10G die: `53 °C`, 10G DOM: `19 °C`, Vcc: `3.34 V` |
| **`TX_DIS` Pin** | Verified live: asserting TX_DIS=1 cleanly drops active 10GBASE-T link with AQR113C partner (AQR 7.0001 0x00AD -> 0x0008, BCM rx_los 0 -> 1). |
| **`RS0` / `RS1` Pins** | Kept at 0, 0. |
| **`RX_LOS` / `TX_FAULT`** | RX_LOS: 0 when copper link is UP, 1 when copper link is DOWN or TX_DIS=1.; TX_FAULT: 0 (normal). |

## Effective Test Capabilities (Inherited from Chipset + Overrides)

| Capability | Status | How to Run | Notes |
|---|---|---|---|
| **Copper Speeds & AN Forcing** | ✅ Verified live | `All 5 speeds (100M/1G/2.5G/5G/10G) verified live against AQR113C; read 7.FFF9 (Broadcom Aux Status Summary) + 7.0001` | Clean 5-speed copper interop with AQR113C (10G LDPC avg_iter=1.143 on partner AQR113C!). |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ✅ Verified live | `Write 0x8016 (CMD_GET_XFI_2P5G_5G) / 0x8017 (SET) or 0x8027 (CMD_GET_USXGMII) / 0x8026 (SET) to 1E.4005, poll 1E.4037==0x0004, read 1E.4038..403D` | GET commands verified live (all return st=0x0004 PASS); defaults to XFI/10GBASE-R rate-match (0x0000). |
| **Internal Die Temp Sensor** | ✅ Verified live | `Write 0x8031 (CMD_GET_CURRENT_TEMP) to 1E.4005, poll 1E.4037==0x0004, read 1E.4038 (degrees C integer); also 0x802F (CMD_GET_CURRENT_VOLTAGE) -> DATA1..4 in 0.1 mV units (0.8V core & 1.8V I/O)` | Verified live: 46 C @ 100M, 47 C @ 1G, 50 C @ 2.5G, 51 C @ 5G, 52-55 C @ 10G! Also reports live 0.808V/0.800V core and 1.869V I/O rails via 0x802F. |
| **Active-Link SNR / Skew / Swap** | ✅ Verified live | `Write 0x8030 (CMD_GET_SNR) to 1E.4005 -> DATA2..5 (1E.4039..403C) = 4-pair SNR in 0.1 dB; write 0x801E (CMD_GET_MSE) -> DATA1..4 = 4-pair raw MSE; read IEEE 1.0082/1.0083/1.0091/1.0092 for pair swap, polarity, backoff, and skew` | Verified live: 2.5G=38.8-38.9 dB, 5G=36.6-37.1 dB, 10G=33.3-33.9 dB! Note IEEE 1.0085..008C stays pinned at 0x8080 (+12.8 dB placeholder); always use CMD_GET_SNR (0x8030) instead. |
| **Active-Link Cable Length** | ⚠️ Partial / limited | `Run Enhanced Cable Diagnostics (1E.4006=0x8000 -> 1.A896..1.A89A); note ECD briefly drops an active link per Broadcom phy_drv_ext3.c` | No non-intrusive active-link cable-length register found; length is reported via ECD (TDR). |
| **LDPC / PCS BER & Histogram** | ⚠️ Partial / limited | `Read IEEE 3.0020 (10GBASE-T PCS status: 0x1001) and 3.0021 (BER / errored blocks: 0x4000)` | Standard IEEE 10GBASE-T PCS BER/errored-block counters work; no AQR-style per-iteration LDPC histogram. |
| **Basic TDR / VCT (Fault + Dist)** | ✅ Verified live | `Write 0x8000 (EXT3_ECDRUN_IMMEDIATE) to 1E.4006, poll bit 11 (0x0800) clear, read 1.A896 (4 nibbles: 1=OK, 2=Open, 3=Intra-Short, 4=Inter-Short) and 1.A897..1.A89A (length per pair)` | Verified live from Broadcom GPL phy_drv_ext3.c! Completed on poll 1 (1E.4006=0x0000) and reported 1.A896=0x1111 (all 4 pairs OK) on terminated CAT6 patch. |
| **Extended Raw-Waveform TDR** | 🔒 NDA-locked / unexposed | — | ECD exposes summary fault code & length only; no public raw TDR reflection waveform buffer. |
| **RF Tone Gen & Power Detector** | 🔒 NDA-locked / unexposed | — | No public single-frequency RF tone generator/detector registers. |
| **4-Pair Noise PSD** | 🔒 NDA-locked / unexposed | — | No public wideband noise PSD capture buffer. |
| **Copper Wire-Speed PktGen** | 🔒 NDA-locked / unexposed | — | Not exposed in public Linux bcm84881.c or GPL phy_drv_ext3.c. |
| **Copper Hardware PktChk / FCS** | 🔒 NDA-locked / unexposed | — | Not exposed in public Linux bcm84881.c or GPL phy_drv_ext3.c. |
| **Copper Deep Line Loopback** | ⬜ Not yet tested | — | Standard IEEE loopback bits present; not yet tested with remote packet burst. |
| **Host SerDes Loopback** | ⬜ Not yet tested | — | MMD 4 returned 0xFFFF on the tested ASF-10G-T80 module. |
| **Optical SFF-8472 DOM** | ❌ Unsupported by silicon | — | Copper RJ45 PHY (no optical transceiver). |

## Bench Log & Artifacts

- **Tested Link Partners:** 10Gtek ASF-10G2-T (AQR113C)
- **Highlights:** First Broadcom BCM84891L (16 nm 80m) module characterized! Verified 5-speed copper interop (100M/1G/2.5G/5G/10G, LDPC avg_iter=1.143), live MDIO Command Handler (1E.4005: Temp 46-55 C, 0.808V/1.869V rails, 4-pair SNR 33-39 dB, 4-pair MSE, XFI/USXGMII mode), live Enhanced Cable Diagnostics (ECD/TDR via 1E.4006 -> 1.A896..1.A89A), and TX_DIS link control.
- **Backup Directory:** [`backups/10gtek_asf-10g-t80_initial`](../../../backups/10gtek_asf-10g-t80_initial/backup.json)
