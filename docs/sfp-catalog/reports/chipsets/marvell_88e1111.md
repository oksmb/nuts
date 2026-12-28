# Chipset: Marvell `88E1111 (Alaska 1G)`

> Auto-generated from `db/chipsets/marvell_88e1111.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Chipset ID:** `marvell_88e1111`
- **Family:** Marvell Alaska 1000BASE-T
- **PHY ID:** `0x01410CC1` (mask `0xFFFFFFF0`)
- **Supported Speeds:** `10M`, `100M`, `1G`
- **Process / Power:** Legacy 1G copper PHY (~0.7-1.0 W, cool)
- **Linux Driver:** `drivers/net/phy/marvell.c`
- **Nuts Verdict:** 🔵 1G Reference

## Summary

Classic 1000BASE-T SFP (GLC-T) PHY exposed directly over I2C 0x56 Clause 22. Fully open-source in Linux marvell.c, including working 4-pair Marvell VCT/TDR (reg 28, pages 0..3) and SGMII-to-Copper host mode switching (reg 27 = 0x9084).

## Test & Capability Matrix (How to Run)

| Capability | Status | How to Run / Recipe | Key Registers | Notes |
|---|---|---|---|---|
| **Copper Speeds & AN Forcing** | ⚠️ Partial / limited | `c22 wr 56 1B 9084 (SGMII-no-clk), c22 wr 56 4 0DE1, c22 wr 56 9 0F00, c22 wr 56 0 9140` | `Reg 0 (BMCR)`<br>`Reg 4 (ANAR)`<br>`Reg 9 (1000BASE-T Ctrl)`<br>`Reg 10 (1000BASE-T Stat)`<br>`Reg 17 (Copper Specific Status)` | 1000M FD verified live between Avago B1 and CXtec B2. GLC-T modules boot in 1000BASE-X with AN off (reg0=0x0140) and may stay down at 100M/10M depending on GLC-T hardware straps. |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ✅ Verified live | `c22 wr 56 1B 9084 && c22 wr 56 0 9140 (switch from default 0x9088 1000BASE-X to SGMII-without-clock to Copper)` | `Reg 27 (0x1B HWCFG_MODE: 0x8=1000BASE-X, 0x4=SGMII-no-clk)`<br>`Reg 22=1 Page 1 Reg 0/1/17 (Fiber/SGMII regs)` | Verified live: Page 1 Reg 0 transitions to 0x1140 (SGMII AN enabled) and enables standalone copper 1000BASE-T bring-up. |
| **Internal Die Temp Sensor** | ❌ Unsupported by silicon | — | — | 88E1111 has no internal temperature sensor. |
| **Active-Link SNR / Skew / Swap** | ⚠️ Partial / limited | `c22 rd 56 11 (Reg 17: speed, duplex, MDI/MDI-X, polarity, cable length bucket); c22 rd 56 A (Reg 10: Master/Slave, RX OK, idle errors); c22 rd 56 15 (Reg 21: RX err cnt)` | `Reg 10 (0x0A)`<br>`Reg 17 (0x11)`<br>`Reg 21 (0x15)` | Provides MDI/MDI-X, polarity, Master/Slave, RX error count, and coarse cable length bucket, but no 10GBASE-T per-pair SNR/skew. |
| **Active-Link Cable Length** | ✅ Verified live | `Read Reg 17 bits 9:7: 0=<50m, 1=50-80m, 2=80-110m, 3=110-140m, 4=>140m` | `Reg 17 (0x11) bits 9:7` | Verified live (<50m bucket at 1000M FD). |
| **LDPC / PCS BER & Histogram** | ❌ Unsupported by silicon | — | — | 1000BASE-T uses PAM-5 / Trellis, not 10G LDPC. |
| **Basic TDR / VCT (Fault + Dist)** | ✅ Verified live | `Force link down (reg0=0x0140), write reg29=0x0018, reg30=0x00C2/0x00CA/0x00C2, reg28=0x8000, reg29=0x0018, reg30=0x0042, wait ~3s, then read reg28 across reg22=0..3 (cm = (8018*d - 287510)/100 for d>=36)` | `Reg 22 (Page 0..3 = Pairs A..D)`<br>`Reg 28 (0x1C VCT Status/Dist)`<br>`Reg 29/30 (VCT init)` | Mainline Linux m88e1111_vct_cable_test_* verified live: 0x10FF (OK/Normal, 100 ohm terminated) with peer ON, and 0x0E2B (d=43 -> 5.72 m reflection on pairs 0 & 1) with peer OFF. |
| **Extended Raw-Waveform TDR** | ❌ Unsupported by silicon | — | — | Legacy VCT returns fault code + single peak distance/amplitude only (no raw waveform capture). |
| **RF Tone Gen & Power Detector** | ❌ Unsupported by silicon | — | — | Not supported on 88E1111. |
| **4-Pair Noise PSD** | ❌ Unsupported by silicon | — | — | Not supported on 88E1111. |
| **Copper Wire-Speed PktGen** | ⬜ Not yet tested | — | — | Not tested on 1G modules. |
| **Copper Hardware PktChk / FCS** | ⬜ Not yet tested | — | — | Not tested on 1G modules. |
| **Copper Deep Line Loopback** | ⬜ Not yet tested | — | `Reg 20 (Extended PHY Specific Control)` | Not tested on 1G modules. |
| **Host SerDes Loopback** | ⬜ Not yet tested | — | `Reg 0 bit 14`<br>`Page 1 Reg 0 bit 14` | Not tested on 1G modules. |
| **Optical SFF-8472 DOM** | ❌ Unsupported by silicon | — | — | 1G copper SFP (no live DOM even when 0x51 EEPROM is populated). |

## Chipset Quirks & Notes

- Default GLC-T power-on state is 1000BASE-X without clock (reg 27 = 0x9088) with Copper AN disabled (reg 0 = 0x0140); link will not come up on a standalone bench until switched to SGMII (0x9084) + AN enabled.
- VCT/TDR (reg 28) hangs at 0x8000 if run while an active copper link is up — must break link first (reg 0 = 0x0140) and run the Marvell reg 29/30 workaround sequence.

## Tested Modules Using This Chipset

| Module | Part Number | Bus & Latency | Temp @ 10G | Status |
|---|---|---|---|---|
| [10Gtek (OEM) ASF-GE-T](../modules/10gtek_asf-ge-t.md) | `ASF-GE-T` | `direct_i2c_c22` (0.5–1 ms) | — | `active` |
| [10Gtek (OEM) ASF-GE2-T (SGMII 10/100/1000)](../modules/10gtek_asf-ge2-t.md) | `ASF-GE2-T (SGMII 10/100/1000)` | `direct_i2c_c22` (0.5–1 ms) | — | `active` |
| [Avago ABCU-5710RZ](../modules/avago_abcu-5710rz.md) | `ABCU-5710RZ` | `direct_i2c_c22` (0.5–1 ms) | — | `active` |
| [CXtec GLC-T-CX (rev 2.0)](../modules/cxtec_glc-t-cx.md) | `GLC-T-CX (rev 2.0)` | `direct_i2c_c22` (0.5–1 ms) | — | `active` |
