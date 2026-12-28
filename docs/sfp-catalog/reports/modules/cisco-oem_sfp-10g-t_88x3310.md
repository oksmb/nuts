# Module: Generic (CISCO-OEM) `SFP-10G-T (rev 07)`

> Auto-generated from `db/modules/cisco-oem_sfp-10g-t_88x3310.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Module ID:** `cisco-oem_sfp-10g-t_88x3310`
- **Chipset:** [Marvell `88X3310 (Alaska X)`](../chipsets/marvell_88x3310.md) (`0x002B09AB`)
- **PHY Firmware:** `0.2.8.0 (1.C011=0x0002, 1.C012=0x0800)`
- **Form Factor / Media / Reach:** `SFP+` / `copper` / `30 m`
- **Bench Unit Status:** `active` (last tested `2026-12-05`)

## Quirks & Warnings

- **⚠️ WARNING:** 0x56 C45 bridge uses bit 5 as R/W: READ = wr [0x20|mmd, hi, lo] (STOP!) -> wait ~1.5-2 ms -> rd 2B; WRITE = wr [0x00|mmd, hi, lo, vh, vl]. Repeated-start c45 rd returns the PREVIOUS register value.
- **ℹ️ INFO:** No RollBall MCU on A2h page 3 (zero *.xx64 risk), and scans 583 C45 regs in 1.99 s (3.4 ms/reg).
- **ℹ️ INFO:** A2h DOM reports live calibrated case temperature (57.8 C @ 10G) and Vcc (3.169 V) out of the box.

## Hardware, Bus & EEPROM Profile

| Field | Value |
|---|---|
| **A0h Vendor / Part / Rev** | `CISCO-OEM` / `SFP-10G-T` / `07` |
| **A0h Serial / Date / OUI** | `GT33EJ00766` / `230320` / `00:00:00` |
| **I2C Addresses** | `0x50`, `0x51`, `0x56` |
| **Live A2h DOM** | `yes` |
| **Management Protocol** | `direct_i2c_c45_rw_bit5` @ `0x56` (2–3.5 ms) |
| **RollBall Config** | `n/a` |
| **Management MCU** | unknown (no RollBall; clean direct I2C-to-C45 bridge at 0x56) |
| **Thermals** | Idle die: `47 °C`, 10G die: `68 °C`, 10G DOM: `57.8 °C`, Vcc: `3.169 V` |
| **`TX_DIS` Pin** | Does NOT reset the 88X3310 PHY; 10G copper link (3.8008=0xEC40) stays up when TX_DIS=1. |
| **`RS0` / `RS1` Pins** | Kept at 0, 0. |
| **`RX_LOS` / `TX_FAULT`** | RX_LOS: 0 when linked / TX_DIS=1.; TX_FAULT: 0 (normal). |

## Effective Test Capabilities (Inherited from Chipset + Overrides)

| Capability | Status | How to Run | Notes |
|---|---|---|---|
| **Copper Speeds & AN Forcing** | ✅ Verified live | `Direct C45 writes to 7.0010, 7.0020 (clear 0x1180 to cap <=1G), 7.8000 (CTRL1000), and 7.0000=0x3200 (restart AN)` | Verified live 100M, 1G, 2.5G, 5G, and 10G against 10Gtek, including direct 88X3310-side 1G AN forcing. |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ✅ Verified live | `Write 1F.F001 = 0x8004 (BIT(15) SWRST + MACTYPE=4: 10GBASE-R + auto-2500BASE-X + auto-SGMII for <=1G); restore 0x8006 for Rate Match` | Verified live mode switching across all 5 speeds: 10G/5G -> 10GBASE-R, 2.5G -> 2500BASE-X (4.2000=0x0140), 1G -> 1000M SGMII+AN (0x1140), 100M -> 100M SGMII+AN (0x3100). |
| **Internal Die Temp Sensor** | ✅ Verified live | `Clear bits 15:14 in 1F.F08A (0xCD00 -> 0x0D00) to enable continuous sampling, then read (1F.F08C & 0xFF) - 75 C` | Disabled by default at power-on (reads 0x9600); once enabled, reports live die temp (~68 C @ 10G). |
| **Active-Link SNR / Skew / Swap** | ✅ Verified live | `Read IEEE 1.0082..1.0092 for margin/skew/swap/backoff, plus Marvell 1.C013..1.C016 (current abs SNR / 10 dB) and 1.C017..1.C01A (min/avg abs SNR / 10 dB)` | Works at 2.5G, 5G, and 10G. 1.C013..1A absolute SNR is a nice bonus (~22.6-27.9 dB @ 10G). |
| **Active-Link Cable Length** | 🔒 NDA-locked / unexposed | — | No public Marvell 88X3310 active cable-length register outside NDA MTD SDK. |
| **LDPC / PCS BER & Histogram** | ⚠️ Partial / limited | `Read standard IEEE 10GBASE-T PCS Status 2 at 3.0021` | Standard IEEE 3.0021 BER/errored-block status only; no Marvell LDPC iteration histogram exposed. |
| **Basic TDR / VCT (Fault + Dist)** | 🔒 NDA-locked / unexposed | — | Hardware supports Marvell VCT/TDR, but 88X3310 MTD SDK register definitions are NDA-restricted (not in mainline marvell10g.c). |
| **Extended Raw-Waveform TDR** | 🔒 NDA-locked / unexposed | — | Not publicly documented. |
| **RF Tone Gen & Power Detector** | 🔒 NDA-locked / unexposed | — | Not publicly documented. |
| **4-Pair Noise PSD** | 🔒 NDA-locked / unexposed | — | Not publicly documented. |
| **Copper Wire-Speed PktGen** | 🔒 NDA-locked / unexposed | — | 3.F010 and 4.F010 exist and are writable, but sit on X-Unit/H-Unit SerDes paths and did not inject frames onto copper without a live host SerDes link. |
| **Copper Hardware PktChk / FCS** | 🔒 NDA-locked / unexposed | — | H-Unit SerDes checker registers exist (4.F021..F029) but did not count incoming 10G copper CRPAT frames from link partner. |
| **Copper Deep Line Loopback** | 🔒 NDA-locked / unexposed | — | All standard loopback bits latch cleanly while keeping 10G link up, but none looped copper CRPAT frames back to the 10Gtek partner. |
| **Host SerDes Loopback** | ⚠️ Partial / limited | `Set 4.1000 bit 14 (0x4000) or 4.F003 bit 12 (0x1000)` | Bits latch cleanly; requires live host SerDes traffic to verify end-to-end. |
| **Optical SFF-8472 DOM** | ❌ Unsupported by silicon | — | Copper PHY (module MCU may still provide calibrated A2h temperature & Vcc DOM). |

## Bench Log & Artifacts

- **Tested Link Partners:** 10Gtek ASF-10G2-T
- **Highlights:** Very clean, fast direct-C45 Marvell 88X3310 module with live DOM + die temp, textbook 5-speed copper + MACTYPE=4 SGMII/2500BASE-X switching, and live absolute 4-pair SNR (1.C013..1A).
- **Backup Directory:** [`backups/generic_88x3310_initial`](../../../backups/generic_88x3310_initial/backup.json)
