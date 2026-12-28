# Nuts — Tested SFP / SFP+ Chipset & Module Catalog

> Bench-verified chipset capability matrix and module directory for Nuts Rev C.
> Machine-readable database: [`catalog.json`](catalog.json). Detailed per-chipset and per-module notes are in [`reports/`](reports/).

**Legend:** ✅ Verified live · ⚠️ Partial / limited · 🔒 NDA-locked · ❌ Unsupported · ⬜ Untested

---

## 1. Chipset Capability Matrix

| Capability | [AQR113C](reports/chipsets/aqr113c.md) | [BCM84891L (Rev B0)](reports/chipsets/broadcom_bcm84891l.md) | [SFF-8472 Optical w/ Live DOM](reports/chipsets/optical_sff8472_dom.md) | [88X3310 (Alaska X)](reports/chipsets/marvell_88x3310.md) | [88E1111 (Alaska 1G)](reports/chipsets/marvell_88e1111.md) | [SFF-8472 Optical (No DOM)](reports/chipsets/optical_sff8472_nodom.md) | [CUX3510C (Alaska M/X)](reports/chipsets/marvell_cux3510c.md) | [1000BASE-T SFP (No I2C PHY Access)](reports/chipsets/opaque_1g_copper_no_i2c.md) |
|---|---|---|---|---|---|---|---|---|
| **Nuts Verdict** | ⭐ Primary (Recommended) | ✅ Secondary Candidate | ✅ Secondary Candidate | 🟡 Bridge Only (No L1 Lab) | 🔵 1G Reference | 🔵 1G Reference | ⛔ Not Recommended | ⛔ Not Recommended |
| **Max Speed** | `10G` | `10G` | `10G` | `10G` | `1G` | `1G` | `10G` | `1G` |
| **Copper Speeds & AN Forcing** | ✅ `verified` | ✅ `verified` | ❌ `unsupported` | ✅ `verified` | ⚠️ `partial` | ❌ `unsupported` | ✅ `verified` | ⚠️ `partial` |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ✅ `verified` | ✅ `verified` | ⚠️ `partial` | ✅ `verified` | ✅ `verified` | ❌ `unsupported` | ✅ `verified` | ❌ `unsupported` |
| **Internal Die Temp Sensor** | ✅ `verified` | ✅ `verified` | ✅ `verified` | ✅ `verified` | ❌ `unsupported` | ❌ `unsupported` | ✅ `verified` | ❌ `unsupported` |
| **Active-Link SNR / Skew / Swap** | ✅ `verified` | ✅ `verified` | ❌ `unsupported` | ✅ `verified` | ⚠️ `partial` | ❌ `unsupported` | ✅ `verified` | ❌ `unsupported` |
| **Active-Link Cable Length** | ✅ `verified` | ⚠️ `partial` | ❌ `unsupported` | 🔒 `nda_locked` | ✅ `verified` | ❌ `unsupported` | 🔒 `nda_locked` | ❌ `unsupported` |
| **LDPC / PCS BER & Histogram** | ✅ `verified` | ⚠️ `partial` | ❌ `unsupported` | ⚠️ `partial` | ❌ `unsupported` | ❌ `unsupported` | ⚠️ `partial` | ❌ `unsupported` |
| **Basic TDR / VCT (Fault + Dist)** | ✅ `verified` | ✅ `verified` | ❌ `unsupported` | 🔒 `nda_locked` | ✅ `verified` | ❌ `unsupported` | 🔒 `nda_locked` | ❌ `unsupported` |
| **Extended Raw-Waveform TDR** | ✅ `verified` | 🔒 `nda_locked` | ❌ `unsupported` | 🔒 `nda_locked` | ❌ `unsupported` | ❌ `unsupported` | 🔒 `nda_locked` | ❌ `unsupported` |
| **RF Tone Gen & Power Detector** | ✅ `verified` | 🔒 `nda_locked` | ❌ `unsupported` | 🔒 `nda_locked` | ❌ `unsupported` | ❌ `unsupported` | 🔒 `nda_locked` | ❌ `unsupported` |
| **4-Pair Noise PSD** | ✅ `verified` | 🔒 `nda_locked` | ❌ `unsupported` | 🔒 `nda_locked` | ❌ `unsupported` | ❌ `unsupported` | 🔒 `nda_locked` | ❌ `unsupported` |
| **Copper Wire-Speed PktGen** | ✅ `verified` | 🔒 `nda_locked` | ❌ `unsupported` | 🔒 `nda_locked` | ⬜ `untested` | ❌ `unsupported` | ❌ `unsupported` | ❌ `unsupported` |
| **Copper Hardware PktChk / FCS** | ✅ `verified` | 🔒 `nda_locked` | ❌ `unsupported` | 🔒 `nda_locked` | ⬜ `untested` | ❌ `unsupported` | ❌ `unsupported` | ❌ `unsupported` |
| **Copper Deep Line Loopback** | ✅ `verified` | ⬜ `untested` | ❌ `unsupported` | 🔒 `nda_locked` | ⬜ `untested` | ❌ `unsupported` | 🔒 `nda_locked` | ❌ `unsupported` |
| **Host SerDes Loopback** | ✅ `verified` | ⬜ `untested` | ❌ `unsupported` | ⚠️ `partial` | ⬜ `untested` | ❌ `unsupported` | ⚠️ `partial` | ❌ `unsupported` |
| **Optical SFF-8472 DOM** | ❌ `unsupported` | ❌ `unsupported` | ✅ `verified` | ❌ `unsupported` | ❌ `unsupported` | ⚠️ `partial` | ❌ `unsupported` | ❌ `unsupported` |

---

## 2. Tested Modules Directory

| Module | Chipset | Management Bus & Latency | Temp @ 10G | Status | Notable Quirks |
|---|---|---|---|---|---|
| [10Gtek `ASF-10G2-T`](reports/modules/10gtek_asf-10g2-t.md) | [AQR113C](reports/chipsets/aqr113c.md) | `rollball` (3–10 ms) | 87.7 °C die | `active` | ⚠️ TX_DIS (PB15) hard-resets the AQR113C PHY; keep TX_DIS=0 during all MDIO operations. |
| [QSFPTEK `QT-SFP-10G-T (rev 03)`](reports/modules/qsfptek_qt-sfp-10g-t.md) | [AQR113C](reports/chipsets/aqr113c.md) | `sff8472_i2c` (0.5–1 ms) | 23.1 °C idle / 45.8 °C DOM | `active` | 🚨 TRAPPED AQR113C! Physical teardown confirmed genuine Marvell/Aquantia AQR113C silicon… |
| [10Gtek (OEM) `ASF-10G-T80 (80m)`](reports/modules/10gtek_asf-10g-t80_bcm84891l.md) | [BCM84891L (Rev B0)](reports/chipsets/broadcom_bcm84891l.md) | `rollball` (86–376 ms) | 53 °C die / 19 °C DOM | `active` | 🚨 SAME ODM 'V1x' / 'csww' MCU FAMILY AS WIITEK (Page 0x03 0xF5..0xFF = 'V13\xFF\xFF\x02… |
| [10Gtek (OEM) `ASF-10G-T80 (80m, 2024 V12 batch)`](reports/modules/10gtek_asf-10g-t80_v12_bcm84891l.md) | [BCM84891L (Rev B0)](reports/chipsets/broadcom_bcm84891l.md) | `rollball` (370–480 ms) | 33 °C die / 14.9 °C DOM | `active` | 🚨 SAME ODM 'V1x' / 'csww' MCU FAMILY (Page 0x03 0xF5..0xFF = 'V12\xFF\x06\x02\x00csww',… |
| [Cisco (Avago OEM) `SFP-10G-SR (SFBR-709SMZ-CS1)`](reports/modules/cisco_sfp-10g-sr.md) | [SFF-8472 Optical w/ Live DOM](reports/chipsets/optical_sff8472_dom.md) | `sff8472_i2c` (0.5–1 ms) | 15.9 °C idle / 16.4 °C DOM | `active` | — |
| [CXtec (Avago OUI, Hidden-DOM HW) `GLC-SX-MM-CX (rev B2, 2015 DOM variant)`](reports/modules/cxtec_glc-sx-mm-cx_hidden-dom.md) | [SFF-8472 Optical w/ Live DOM](reports/chipsets/optical_sff8472_dom.md) | `sff8472_i2c` (0.5–1 ms) | 13.8 °C idle / 16.1 °C DOM | `active` | — |
| [CXtec `SFP-10G-SR-CX`](reports/modules/cxtec_sfp-10g-sr-cx.md) | [SFF-8472 Optical w/ Live DOM](reports/chipsets/optical_sff8472_dom.md) | `sff8472_i2c` (0.5–1 ms) | 22.1 °C idle / 22.8 °C DOM | `active` | — |
| [Intel (Finisar OEM) `FTLX8571D3BCV-IT`](reports/modules/intel_ftlx8571d3bcv-it.md) | [SFF-8472 Optical w/ Live DOM](reports/chipsets/optical_sff8472_dom.md) | `sff8472_i2c` (0.5–1 ms) | 18.2 °C idle / 18.5 °C DOM | `active` | — |
| [Wiitek `UF-RJ45-10G-100 (100m)`](reports/modules/wiitek_uf-rj45-10g-100_bcm84891l.md) | [BCM84891L (Rev B0)](reports/chipsets/broadcom_bcm84891l.md) | `rollball` (11.2–375.7 ms) | 41 °C die / 21.9 °C DOM | `active` | 🚨 SAME ODM 'V13' / 'csww' MCU PLATFORM AS 10GTEK ASF-10G-T80 & WIITEK V10 (Page 0x03 0x… |
| [Generic (CISCO-OEM) `SFP-10G-T (rev 07)`](reports/modules/cisco-oem_sfp-10g-t_88x3310.md) | [88X3310 (Alaska X)](reports/chipsets/marvell_88x3310.md) | `direct_i2c_c45_rw_bit5` (2–3.5 ms) | 68 °C die / 57.8 °C DOM | `active` | ⚠️ 0x56 C45 bridge uses bit 5 as R/W: READ = wr [0x20\|mmd, hi, lo] (STOP!) -> wait ~1.5… |
| [10Gtek (OEM) `ASF-GE-T`](reports/modules/10gtek_asf-ge-t.md) | [88E1111 (Alaska 1G)](reports/chipsets/marvell_88e1111.md) | `direct_i2c_c22` (0.5–1 ms) | — | `active` | — |
| [10Gtek (OEM) `ASF-GE2-T (SGMII 10/100/1000)`](reports/modules/10gtek_asf-ge2-t.md) | [88E1111 (Alaska 1G)](reports/chipsets/marvell_88e1111.md) | `direct_i2c_c22` (0.5–1 ms) | — | `active` | ⚠️ TX_DIS=1 holds the 88E1111 in hardware reset (0x56 disappears from I2C scan until TX_… |
| [AMC Optics (OEM) `GLC-SX-MM-AMC (EEPROM: GLC-SX-MM-A rev 2.0)`](reports/modules/amc_glc-sx-mm-amc.md) | [SFF-8472 Optical (No DOM)](reports/chipsets/optical_sff8472_nodom.md) | `eeprom_only` (0.5–1 ms) | — | `active` | ⚠️ Raw writable 1 KB (AT24C08-style) EEPROM responds across 4 I2C addresses (0x50, 0x51,… |
| [Avago `ABCU-5710RZ`](reports/modules/avago_abcu-5710rz.md) | [88E1111 (Alaska 1G)](reports/chipsets/marvell_88e1111.md) | `direct_i2c_c22` (0.5–1 ms) | — | `active` | ⚠️ TX_DIS=1 holds the 88E1111 in hardware reset (0x56 NACKs). |
| [CXtec (Avago OEM) `GLC-SX-MM-CX (rev B2)`](reports/modules/cxtec_glc-sx-mm-cx.md) | [SFF-8472 Optical (No DOM)](reports/chipsets/optical_sff8472_nodom.md) | `eeprom_only` (0.5–1 ms) | — | `active` | — |
| [CXtec `GLC-T-CX (rev 2.0)`](reports/modules/cxtec_glc-t-cx.md) | [88E1111 (Alaska 1G)](reports/chipsets/marvell_88e1111.md) | `direct_i2c_c22` (0.5–1 ms) | — | `active` | ⚠️ TX_DIS=1 holds the 88E1111 in hardware reset (0x56 NACKs). |
| [Baudcom `BDTR-GB-P1RC (rev A)`](reports/modules/baudcom_bdtr-gb-p1rc.md) | [1000BASE-T SFP (No I2C PHY Access)](reports/chipsets/opaque_1g_copper_no_i2c.md) | `none` (—) | — | `active` | ⚠️ No I2C PHY interface at 0x56 (and no RollBall): completely opaque to I2C diagnostics. |
| [TP-Link Omada `SM331T(UN) v3.6`](reports/modules/omada_sm331t.md) | [1000BASE-T SFP (No I2C PHY Access)](reports/chipsets/opaque_1g_copper_no_i2c.md) | `none` (0.5–1 ms) | — | `active` | ⚠️ No standard Clause 22 PHY at I2C 0x56 (and no RollBall). Instead responds at I2C 0x54… |
| [Wiitek `SFP-10G-T (rev 1)`](reports/modules/wiitek_sfp-10g-t_cux3510c.md) | [CUX3510C (Alaska M/X)](reports/chipsets/marvell_cux3510c.md) | `rollball` (300–365 ms) | 54 °C die | `bricked_in_0x57_bootloader` | 🚨 THE *.xx64 LANDMINE (reproduced 2-for-2): Writing 0x64 to A2h Page 0x03 reg 0x83 — wh… |
| [WTTOGTEC (WINTOP) `10G-SFP+-T (80m)`](reports/modules/wttogtec_10g-sfp-t80_cux3510c.md) | [CUX3510C (Alaska M/X)](reports/chipsets/marvell_cux3510c.md) | `rollball` (18.5–365 ms) | 36 °C die / 32.4 °C DOM | `active` | 🚨 EXACT SAME 'V10' / 'csww' MCU FAMILY AS WIITEK (Page 0x03 0xF5..0xFF = 'V10\xFF\xFF\x… |
| [XZSNET `XZS-SFP1G-T (rev FG02)`](reports/modules/xzsnet_xzs-sfp1g-t.md) | [1000BASE-T SFP (No I2C PHY Access)](reports/chipsets/opaque_1g_copper_no_i2c.md) | `none` (—) | — | `active` | ⚠️ No I2C PHY interface at 0x56 (and no RollBall): completely opaque to I2C diagnostics. |
