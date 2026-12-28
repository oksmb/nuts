# Chipset: Broadcom `BCM84891L (Rev B0)`

> Auto-generated from `db/chipsets/broadcom_bcm84891l.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Chipset ID:** `broadcom_bcm84891l`
- **Family:** Broadcom 16 nm 10GBASE-T / Multi-Gig (BCM84881 / BCM84891)
- **PHY ID:** `0x35905081` (mask `0xFFFFFFF0`)
- **Supported Speeds:** `100M`, `1G`, `2.5G`, `5G`, `10G`
- **Process / Power:** 16 nm CMOS, 0.8V core + 1.8V I/O (~1.8-2.2 W, 80 m 10GBASE-T rated, cool ~46-55 C linked)
- **Linux Driver:** `drivers/net/phy/bcm84881.c (mainline) & Broadcom GPL phy_drv_ext3.c`
- **Nuts Verdict:** ✅ Secondary Candidate

## Summary

Cool-running 16 nm 80 m-rated 5-speed copper PHY with an open-source-documented MDIO Command Handler (1E.4005 / 1E.4037 / 1E.4038..403D from Broadcom GPL phy_drv_ext3.c) exposing live die temperature, internal core/IO voltages, 4-pair absolute SNR (2.5G/5G/10G), 4-pair MSE, host SerDes mode controls, AND working Enhanced Cable Diagnostics (ECD/TDR via 1E.4006 -> 1.A896..1.A89A). Lacks AQR113C's raw TDR waveform, RF tone gen/detect, wideband PSD, and internal packet generator.

## Test & Capability Matrix (How to Run)

| Capability | Status | How to Run / Recipe | Key Registers | Notes |
|---|---|---|---|---|
| **Copper Speeds & AN Forcing** | ✅ Verified live | `All 5 speeds (100M/1G/2.5G/5G/10G) verified live against AQR113C; read 7.FFF9 (Broadcom Aux Status Summary) + 7.0001` | `7.0001 (AN status)`<br>`7.FFE0..7.FFFF (C22 MII shadow)`<br>`7.FFF9 (Aux Status: FD1C=100M, FF1C=1G, F81C=2.5G, F91C=5G, FA1C=10G)` | Clean 5-speed copper interop with AQR113C (10G LDPC avg_iter=1.143 on partner AQR113C!). |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ✅ Verified live | `Write 0x8016 (CMD_GET_XFI_2P5G_5G) / 0x8017 (SET) or 0x8027 (CMD_GET_USXGMII) / 0x8026 (SET) to 1E.4005, poll 1E.4037==0x0004, read 1E.4038..403D` | `1E.4005 (CMD)`<br>`1E.4037 (STATUS: 0x0004=PASS)`<br>`1E.4038..403D (DATA1..6)`<br>`CMD 0x800E/0x800F (KR)`<br>`CMD 0x8016/0x8017 (XFI 2.5G/5G)`<br>`CMD 0x8026/0x8027 (USXGMII)`<br>`CMD 0x802D/0x802E (XFI polarity)` | GET commands verified live (all return st=0x0004 PASS); defaults to XFI/10GBASE-R rate-match (0x0000). |
| **Internal Die Temp Sensor** | ✅ Verified live | `Write 0x8031 (CMD_GET_CURRENT_TEMP) to 1E.4005, poll 1E.4037==0x0004, read 1E.4038 (degrees C integer); also 0x802F (CMD_GET_CURRENT_VOLTAGE) -> DATA1..4 in 0.1 mV units (0.8V core & 1.8V I/O)` | `1E.4005=0x8031 (CMD_GET_CURRENT_TEMP)`<br>`1E.4005=0x802F (CMD_GET_CURRENT_VOLTAGE)`<br>`1E.4037 (STATUS)`<br>`1E.4038..403B (DATA1..4)` | Verified live: 46 C @ 100M, 47 C @ 1G, 50 C @ 2.5G, 51 C @ 5G, 52-55 C @ 10G! Also reports live 0.808V/0.800V core and 1.869V I/O rails via 0x802F. |
| **Active-Link SNR / Skew / Swap** | ✅ Verified live | `Write 0x8030 (CMD_GET_SNR) to 1E.4005 -> DATA2..5 (1E.4039..403C) = 4-pair SNR in 0.1 dB; write 0x801E (CMD_GET_MSE) -> DATA1..4 = 4-pair raw MSE; read IEEE 1.0082/1.0083/1.0091/1.0092 for pair swap, polarity, backoff, and skew` | `1E.4005=0x8030 (CMD_GET_SNR -> 1E.4039..403C in 0.1 dB)`<br>`1E.4005=0x801E (CMD_GET_MSE -> 1E.4038..403B)`<br>`1.0082 (swap/pol)`<br>`1.0083 (TX backoff)`<br>`1.0091..92 (skew)` | Verified live: 2.5G=38.8-38.9 dB, 5G=36.6-37.1 dB, 10G=33.3-33.9 dB! Note IEEE 1.0085..008C stays pinned at 0x8080 (+12.8 dB placeholder); always use CMD_GET_SNR (0x8030) instead. |
| **Active-Link Cable Length** | ⚠️ Partial / limited | `Run Enhanced Cable Diagnostics (1E.4006=0x8000 -> 1.A896..1.A89A); note ECD briefly drops an active link per Broadcom phy_drv_ext3.c` | `1E.4006 (ECD_CTRL)`<br>`1.A896 (ECD_RESULTS)`<br>`1.A897..1.A89A (ECD_CABLE_LEN A..D)` | No non-intrusive active-link cable-length register found; length is reported via ECD (TDR). |
| **LDPC / PCS BER & Histogram** | ⚠️ Partial / limited | `Read IEEE 3.0020 (10GBASE-T PCS status: 0x1001) and 3.0021 (BER / errored blocks: 0x4000)` | `3.0020 (PCS status)`<br>`3.0021 (BER & errored block counters)` | Standard IEEE 10GBASE-T PCS BER/errored-block counters work; no AQR-style per-iteration LDPC histogram. |
| **Basic TDR / VCT (Fault + Dist)** | ✅ Verified live | `Write 0x8000 (EXT3_ECDRUN_IMMEDIATE) to 1E.4006, poll bit 11 (0x0800) clear, read 1.A896 (4 nibbles: 1=OK, 2=Open, 3=Intra-Short, 4=Inter-Short) and 1.A897..1.A89A (length per pair)` | `1E.4006 (EXT3_ECD_CTRL_STATUS)`<br>`1.A896 (EXT3_ECD_RESULTS)`<br>`1.A897..1.A89A (EXT3_ECD_CABLE_LEN A..D)` | Verified live from Broadcom GPL phy_drv_ext3.c! Completed on poll 1 (1E.4006=0x0000) and reported 1.A896=0x1111 (all 4 pairs OK) on terminated CAT6 patch. |
| **Extended Raw-Waveform TDR** | 🔒 NDA-locked / unexposed | — | — | ECD exposes summary fault code & length only; no public raw TDR reflection waveform buffer. |
| **RF Tone Gen & Power Detector** | 🔒 NDA-locked / unexposed | — | — | No public single-frequency RF tone generator/detector registers. |
| **4-Pair Noise PSD** | 🔒 NDA-locked / unexposed | — | — | No public wideband noise PSD capture buffer. |
| **Copper Wire-Speed PktGen** | 🔒 NDA-locked / unexposed | — | — | Not exposed in public Linux bcm84881.c or GPL phy_drv_ext3.c. |
| **Copper Hardware PktChk / FCS** | 🔒 NDA-locked / unexposed | — | — | Not exposed in public Linux bcm84881.c or GPL phy_drv_ext3.c. |
| **Copper Deep Line Loopback** | ⬜ Not yet tested | — | `1.0000 bit 0 (PMA loopback)`<br>`3.0000 bit 14 (PCS loopback)`<br>`7.FFE0 bit 14 (MII loopback)` | Standard IEEE loopback bits present; not yet tested with remote packet burst. |
| **Host SerDes Loopback** | ⬜ Not yet tested | — | `4.0000 (not exposed: reads 0xFFFF on this module)` | MMD 4 returned 0xFFFF on the tested ASF-10G-T80 module. |
| **Optical SFF-8472 DOM** | ❌ Unsupported by silicon | — | — | Copper RJ45 PHY (no optical transceiver). |

## Chipset Quirks & Notes

- IEEE 10GBASE-T SNR registers 1.0085..1.008C stay pinned at 0x8080 (+12.8 dB); use Broadcom MDIO Command Handler 1E.4005=0x8030 (CMD_GET_SNR) -> 1E.4039..403C for real per-pair SNR (0.1 dB/LSB).
- Broadcom MDIO Command Handler (1E.4005 CMD, 1E.4037 STATUS, 1E.4038..403D DATA1..6) leaves unused DATA registers holding values from the previous command — only read the DATA slots defined for the command you ran.
- Classic Broadcom 1G expansion registers at 7.FFF7/7.FFF5 (0x0FC0..0x0FC5) do NOT run ECD on BCM84891L; use the C45 EXT3 ECD registers 1E.4006 -> 1.A896..1.A89A instead.

## Tested Modules Using This Chipset

| Module | Part Number | Bus & Latency | Temp @ 10G | Status |
|---|---|---|---|---|
| [10Gtek (OEM) ASF-10G-T80 (80m)](../modules/10gtek_asf-10g-t80_bcm84891l.md) | `ASF-10G-T80 (80m)` | `rollball` (86–376 ms) | 53 °C die / 19 °C DOM | `active` |
| [10Gtek (OEM) ASF-10G-T80 (80m, 2024 V12 batch)](../modules/10gtek_asf-10g-t80_v12_bcm84891l.md) | `ASF-10G-T80 (80m, 2024 V12 batch)` | `rollball` (370–480 ms) | 33 °C die / 14.9 °C DOM | `active` |
| [Wiitek UF-RJ45-10G-100 (100m)](../modules/wiitek_uf-rj45-10g-100_bcm84891l.md) | `UF-RJ45-10G-100 (100m)` | `rollball` (11.2–375.7 ms) | 41 °C die / 21.9 °C DOM | `active` |
