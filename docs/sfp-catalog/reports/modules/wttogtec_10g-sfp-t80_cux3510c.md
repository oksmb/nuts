# Module: WTTOGTEC (WINTOP) `10G-SFP+-T (80m)`

> Auto-generated from `db/modules/wttogtec_10g-sfp-t80_cux3510c.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Module ID:** `wttogtec_10g-sfp-t80_cux3510c`
- **Chipset:** [Marvell `CUX3510C (Alaska M/X)`](../chipsets/marvell_cux3510c.md) (`0x002B0BCC`)
- **PHY Firmware:** `11.0.4.12 (1.C011=0x0B00, 1.C012=0x040C, 1.C050=0x007E)`
- **Form Factor / Media / Reach:** `SFP+` / `copper` / `80 m`
- **Bench Unit Status:** `active` (last tested `2026-12-15`)

## Quirks & Warnings

- **🚨 CRITICAL:** EXACT SAME 'V10' / 'csww' MCU FAMILY AS WIITEK (Page 0x03 0xF5..0xFF = 'V10\xFF\xFF\x0A\x00csww')! NEVER issue any RollBall C45 read/write with reg_lo == 0x64 (guarded automatically by block_reg_lo_64=True in host/sfp_lab.py), or it will trip the persistent 0x57 IAP bootloader.
- **ℹ️ INFO:** OEM WINTOP hardware behind the Wiitek SFP-10G-T (WT_572_V2_2), running newer Marvell CUX3510C firmware 11.0.4.12 (1.C011=0x0B00, 1.C012=0x040C) and rated at its true 80m reach. Unlike the Wiitek sample, A2h DOM is live (27.6 C idle -> 32.4 C linked @ 10G, Vcc 3.28-3.33 V, tracking the 36 C silicon die temp at 3.8042 closely).
- **ℹ️ INFO:** A2h Page 0x00/0x01 carries Cisco SFP-10G-SR compatibility CLEI/PID coding ('COUIA8NCAA10-2415-03V03 ... SFP-10G-SR'). I2C 0x56 exposes a read-only byte-addressed shadow of MMD 1 regs 0..2 (2040 0082 002B).

## Hardware, Bus & EEPROM Profile

| Field | Value |
|---|---|
| **A0h Vendor / Part / Rev** | `WINTOP` / `10G-SFP+-T` / `1` |
| **A0h Serial / Date / OUI** | `2604210129` / `260421` / `00:00:00` |
| **I2C Addresses** | `0x50`, `0x51`, `0x56` |
| **Live A2h DOM** | `yes` |
| **Management Protocol** | `rollball` @ `0x51` (18.5–365 ms) |
| **RollBall Config** | `rb cfg 2000 500 1` |
| **Management MCU** | ODM 'V10' / 'csww' RollBall MCU (GigaDevice GD32E230F8 family, identical to Wiitek WT_572_V2_2 OEM platform) |
| **Thermals** | Idle die: `21 °C`, 10G die: `36 °C`, 10G DOM: `32.4 °C`, Vcc: `3.28 V` |
| **`TX_DIS` Pin** | Kept at 0. |
| **`RS0` / `RS1` Pins** | Kept at 0, 0. |
| **`RX_LOS` / `TX_FAULT`** | RX_LOS: 1 when unlinked; 0 when copper link is UP.; TX_FAULT: 0 (normal). |

## Effective Test Capabilities (Inherited from Chipset + Overrides)

| Capability | Status | How to Run | Notes |
|---|---|---|---|
| **Copper Speeds & AN Forcing** | ✅ Verified live | `Standard C45 AN regs 7.0010, 7.0020, 7.8000, 7.0000=0x3200 (or force from link partner)` | Verified live 100M, 1G, 2.5G, 5G, and 10G against 10Gtek. |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ✅ Verified live | `Write 1F.F001 = 0x8004 (SWRST + MACTYPE=4: 10GBASE-R + auto-SGMII for <=1G); restore 0x8006` | Verified 1F.F001=0x8004 enables SGMII in-band AN (4.2000 shifts 0x0140 -> 0x1140 @ 1G, 0x3140 @ 100M). Bit 11 (0x0800) auto-sets when link is down and clears when linked. |
| **Internal Die Temp Sensor** | ✅ Verified live | `Read (3.8042 & 0xFF) - 75 C (uses 88E2110 PCS temp register, NOT 1F.F08C)` | Live out of the box with no init required: 42-54 C linked @ 10G, 43-44 C idle. |
| **Active-Link SNR / Skew / Swap** | ✅ Verified live | `Read IEEE 802.3an 1.0082..1.0092 (avoid any *.xx64 reg on Wiitek V10 MCU!)` | Both Operating SNR and Minimum SNR work live at 2.5G/5G/10G (saturates at +9.5 dB on 5G/2.5G). |
| **Active-Link Cable Length** | 🔒 NDA-locked / unexposed | — | Not exposed publicly. |
| **LDPC / PCS BER & Histogram** | ⚠️ Partial / limited | `Read IEEE 10GBASE-T PCS Status 1/2 at 3.0020..3.0021` | Standard IEEE PCS status only; no LDPC iteration histogram. |
| **Basic TDR / VCT (Fault + Dist)** | 🔒 NDA-locked / unexposed | — | Marvell VCT/TDR is NDA-locked. |
| **Extended Raw-Waveform TDR** | 🔒 NDA-locked / unexposed | — | Not publicly documented. |
| **RF Tone Gen & Power Detector** | 🔒 NDA-locked / unexposed | — | Not publicly documented. |
| **4-Pair Noise PSD** | 🔒 NDA-locked / unexposed | — | Not publicly documented. |
| **Copper Wire-Speed PktGen** | ❌ Unsupported by silicon | — | Standard 88X3310 packet generator offsets 3.F010 and 4.F010 are unpopulated (read/write 0x0000). |
| **Copper Hardware PktChk / FCS** | ❌ Unsupported by silicon | — | Unpopulated at 3.F010/4.F010. |
| **Copper Deep Line Loopback** | 🔒 NDA-locked / unexposed | — | Loopback bits latch cleanly without dropping 10G link, but did not loop 10G copper CRPAT frames back to the link partner. |
| **Host SerDes Loopback** | ⚠️ Partial / limited | `Set 4.1000 bit 14 or 4.F003 bit 12` | Bits latch cleanly; requires live host SerDes traffic to verify. |
| **Optical SFF-8472 DOM** | ❌ Unsupported by silicon | — | Copper PHY; use 3.8042 for live die temp. |

## Bench Log & Artifacts

- **Tested Link Partners:** 10Gtek ASF-10G2-T (AQR113C)
- **Highlights:** Identified as OEM WINTOP / Marvell CUX3510C (0x002B0BCC, FW 11.0.4.12) with the same 'V10/csww' MCU as Wiitek (safely protected by block_reg_lo_64). Verified crisp 10GBASE-T interop with AQR113C (LDPC avg_iter=1.049, 0 errors), live IEEE 802.3an Op/Min SNR, cool 36 C die temp (3.8042), and working live A2h DOM (32.4 C, 3.28 V).
- **Backup Directory:** [`captures/wttogtec_10g-sfp-t80`](../../../captures/wttogtec_10g-sfp-t80/backup.json)
- **Captures:** [`probe_56.json`](../../../captures/wttogtec_10g-sfp-t80/probe_56.json), [`live_link_acm0.json`](../../../captures/wttogtec_10g-sfp-t80/live_link_acm0.json), [`partner_aqr_link.json`](../../../captures/wttogtec_10g-sfp-t80/partner_aqr_link.json)
