# Chipset: Marvell `88X3310 (Alaska X)`

> Auto-generated from `db/chipsets/marvell_88x3310.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Chipset ID:** `marvell_88x3310`
- **Family:** Marvell Alaska X 10GBASE-T
- **PHY ID:** `0x002B09AB` (mask `0xFFFFFFF0`)
- **Supported Speeds:** `10M`, `100M`, `1G`, `2.5G`, `5G`, `10G`
- **Process / Power:** 28 nm, ~2.4-2.7 W @ 10G (~68 C die in still bench air)
- **Linux Driver:** `drivers/net/phy/marvell10g.c`
- **Nuts Verdict:** 🟡 Bridge Only (No L1 Lab)

## Summary

Classic Marvell 10G multi-gig PHY. Clean 5-speed copper, textbook host SGMII/2500BASE-X switching (1F.F001 = 0x8004), live die temp, and bonus absolute 4-pair SNR (1.C013..1A), but Marvell's VCT/TDR and copper-side PktGen/deep loopback registers remain NDA-locked.

## Test & Capability Matrix (How to Run)

| Capability | Status | How to Run / Recipe | Key Registers | Notes |
|---|---|---|---|---|
| **Copper Speeds & AN Forcing** | ✅ Verified live | `Direct C45 writes to 7.0010, 7.0020 (clear 0x1180 to cap <=1G), 7.8000 (CTRL1000), and 7.0000=0x3200 (restart AN)` | `3.8008 (MV_PCS_CSSR1: 0xEC00=10G, 0xEC48=5G, 0xEC44=2.5G, 0xBC40=1G, 0x7C40=100M)`<br>`7.0010`<br>`7.0020`<br>`7.8000` | Verified live 100M, 1G, 2.5G, 5G, and 10G against 10Gtek, including direct 88X3310-side 1G AN forcing. |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ✅ Verified live | `Write 1F.F001 = 0x8004 (BIT(15) SWRST + MACTYPE=4: 10GBASE-R + auto-2500BASE-X + auto-SGMII for <=1G); restore 0x8006 for Rate Match` | `1F.F001 (MV_V2_PORT_CTRL)`<br>`4.1000/4.1001 (H-Unit 10GBASE-R)`<br>`4.2000/4.2001 (H-Unit 2500X/1000X/SGMII)` | Verified live mode switching across all 5 speeds: 10G/5G -> 10GBASE-R, 2.5G -> 2500BASE-X (4.2000=0x0140), 1G -> 1000M SGMII+AN (0x1140), 100M -> 100M SGMII+AN (0x3100). |
| **Internal Die Temp Sensor** | ✅ Verified live | `Clear bits 15:14 in 1F.F08A (0xCD00 -> 0x0D00) to enable continuous sampling, then read (1F.F08C & 0xFF) - 75 C` | `1F.F08A (MV_V2_TEMP_CTRL)`<br>`1F.F08C (MV_V2_TEMP: low byte - 75 C)` | Disabled by default at power-on (reads 0x9600); once enabled, reports live die temp (~68 C @ 10G). |
| **Active-Link SNR / Skew / Swap** | ✅ Verified live | `Read IEEE 1.0082..1.0092 for margin/skew/swap/backoff, plus Marvell 1.C013..1.C016 (current abs SNR / 10 dB) and 1.C017..1.C01A (min/avg abs SNR / 10 dB)` | `1.0082 (swap/pol)`<br>`1.0083 (backoff)`<br>`1.0085..1.008C (Op & Min SNR margin)`<br>`1.0091..1.0092 (skew)`<br>`1.C013..1.C01A (true absolute 4-pair SNR in 0.1 dB)` | Works at 2.5G, 5G, and 10G. 1.C013..1A absolute SNR is a nice bonus (~22.6-27.9 dB @ 10G). |
| **Active-Link Cable Length** | 🔒 NDA-locked / unexposed | — | — | No public Marvell 88X3310 active cable-length register outside NDA MTD SDK. |
| **LDPC / PCS BER & Histogram** | ⚠️ Partial / limited | `Read standard IEEE 10GBASE-T PCS Status 2 at 3.0021` | `3.0020..3.0021 (IEEE 10GBASE-T PCS Status 1/2)` | Standard IEEE 3.0021 BER/errored-block status only; no Marvell LDPC iteration histogram exposed. |
| **Basic TDR / VCT (Fault + Dist)** | 🔒 NDA-locked / unexposed | — | — | Hardware supports Marvell VCT/TDR, but 88X3310 MTD SDK register definitions are NDA-restricted (not in mainline marvell10g.c). |
| **Extended Raw-Waveform TDR** | 🔒 NDA-locked / unexposed | — | — | Not publicly documented. |
| **RF Tone Gen & Power Detector** | 🔒 NDA-locked / unexposed | — | — | Not publicly documented. |
| **4-Pair Noise PSD** | 🔒 NDA-locked / unexposed | — | — | Not publicly documented. |
| **Copper Wire-Speed PktGen** | 🔒 NDA-locked / unexposed | — | `3.F010 (X-Unit PktGen=0x0500)`<br>`4.F010 (H-Unit PktGen=0x1D00)`<br>`4.F01B..F029 (48-bit TX/RX/Err counters, mv88e6390 layout)` | 3.F010 and 4.F010 exist and are writable, but sit on X-Unit/H-Unit SerDes paths and did not inject frames onto copper without a live host SerDes link. |
| **Copper Hardware PktChk / FCS** | 🔒 NDA-locked / unexposed | — | `4.F010 bit 0`<br>`4.F021..F029` | H-Unit SerDes checker registers exist (4.F021..F029) but did not count incoming 10G copper CRPAT frames from link partner. |
| **Copper Deep Line Loopback** | 🔒 NDA-locked / unexposed | — | `3.F003.12`<br>`4.F003.12`<br>`1.C000.14`<br>`3.8000.14`<br>`3.0000.14` | All standard loopback bits latch cleanly while keeping 10G link up, but none looped copper CRPAT frames back to the 10Gtek partner. |
| **Host SerDes Loopback** | ⚠️ Partial / limited | `Set 4.1000 bit 14 (0x4000) or 4.F003 bit 12 (0x1000)` | `4.1000.14`<br>`4.F003.12` | Bits latch cleanly; requires live host SerDes traffic to verify end-to-end. |
| **Optical SFF-8472 DOM** | ❌ Unsupported by silicon | — | — | Copper PHY (module MCU may still provide calibrated A2h temperature & Vcc DOM). |

## Chipset Quirks & Notes

- Die temperature sensor in 1F.F08C reads 0x9600 (0 C raw) until continuous sampling is enabled by clearing bits 15:14 of 1F.F08A.
- True absolute 4-pair SNR (0.1 dB/LSB) is readable at 1.C013..1.C016 (current) and 1.C017..1.C01A (min/avg).
- H-Unit SerDes packet generator/checker (4.F010..4.F029) shares the exact Marvell mv88e6390 register layout.

## Tested Modules Using This Chipset

| Module | Part Number | Bus & Latency | Temp @ 10G | Status |
|---|---|---|---|---|
| [Generic (CISCO-OEM) SFP-10G-T (rev 07)](../modules/cisco-oem_sfp-10g-t_88x3310.md) | `SFP-10G-T (rev 07)` | `direct_i2c_c45_rw_bit5` (2–3.5 ms) | 68 °C die / 57.8 °C DOM | `active` |
