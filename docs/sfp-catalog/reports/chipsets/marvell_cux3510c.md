# Chipset: Marvell `CUX3510C (Alaska M/X)`

> Auto-generated from `db/chipsets/marvell_cux3510c.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Chipset ID:** `marvell_cux3510c`
- **Family:** Marvell CUX3510 / CUX3610 Low-Power 10GBASE-T
- **PHY ID:** `0x002B0BCC` (mask `0xFFFFFFF0`)
- **Supported Speeds:** `10M`, `100M`, `1G`, `2.5G`, `5G`, `10G`
- **Process / Power:** Modern low-power bare-die flip-chip (~1.5-1.8 W @ 10G; 42-54 C die in still bench air)
- **Linux Driver:** `drivers/net/phy/marvell10g.c (compatible register layout; PHY ID 0x002B0BCC newer than mainline marvell_phy.h)`
- **Nuts Verdict:** ⛔ Not Recommended

## Summary

Impressive thermals (42-54 C @ 10G via bare-die flip-chip package) with 5-speed copper, 1F.F001=0x8004 host SGMII switching, and IEEE 802.3an SNR/skew, but Marvell VCT/TDR is NDA-locked and even 88X3310's 3.F010/4.F010 PktGen registers are unpopulated.

## Test & Capability Matrix (How to Run)

| Capability | Status | How to Run / Recipe | Key Registers | Notes |
|---|---|---|---|---|
| **Copper Speeds & AN Forcing** | ✅ Verified live | `Standard C45 AN regs 7.0010, 7.0020, 7.8000, 7.0000=0x3200 (or force from link partner)` | `3.8008 (MV_PCS_CSSR1: 0xEC40=10G, 0xEC48=5G, 0xEC04=2.5G, 0xBC00=1G, 0xAC00=100M)`<br>`7.0020`<br>`7.8000` | Verified live 100M, 1G, 2.5G, 5G, and 10G against 10Gtek. |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ✅ Verified live | `Write 1F.F001 = 0x8004 (SWRST + MACTYPE=4: 10GBASE-R + auto-SGMII for <=1G); restore 0x8006` | `1F.F001 (MV_V2_PORT_CTRL)`<br>`4.1000/4.1001 (H-Unit BASE-R)`<br>`4.2000/4.2001 (H-Unit 1000X/SGMII)` | Verified 1F.F001=0x8004 enables SGMII in-band AN (4.2000 shifts 0x0140 -> 0x1140 @ 1G, 0x3140 @ 100M). Bit 11 (0x0800) auto-sets when link is down and clears when linked. |
| **Internal Die Temp Sensor** | ✅ Verified live | `Read (3.8042 & 0xFF) - 75 C (uses 88E2110 PCS temp register, NOT 1F.F08C)` | `3.8042 (MV_PCS_TEMP: low byte - 75 C)` | Live out of the box with no init required: 42-54 C linked @ 10G, 43-44 C idle. |
| **Active-Link SNR / Skew / Swap** | ✅ Verified live | `Read IEEE 802.3an 1.0082..1.0092 (avoid any *.xx64 reg on Wiitek V10 MCU!)` | `1.0082 (swap/pol)`<br>`1.0083 (backoff)`<br>`1.0085..1.008C (Op & Min SNR)`<br>`1.0091..1.0092 (skew)` | Both Operating SNR and Minimum SNR work live at 2.5G/5G/10G (saturates at +9.5 dB on 5G/2.5G). |
| **Active-Link Cable Length** | 🔒 NDA-locked / unexposed | — | — | Not exposed publicly. |
| **LDPC / PCS BER & Histogram** | ⚠️ Partial / limited | `Read IEEE 10GBASE-T PCS Status 1/2 at 3.0020..3.0021` | `3.0020..3.0021` | Standard IEEE PCS status only; no LDPC iteration histogram. |
| **Basic TDR / VCT (Fault + Dist)** | 🔒 NDA-locked / unexposed | — | — | Marvell VCT/TDR is NDA-locked. |
| **Extended Raw-Waveform TDR** | 🔒 NDA-locked / unexposed | — | — | Not publicly documented. |
| **RF Tone Gen & Power Detector** | 🔒 NDA-locked / unexposed | — | — | Not publicly documented. |
| **4-Pair Noise PSD** | 🔒 NDA-locked / unexposed | — | — | Not publicly documented. |
| **Copper Wire-Speed PktGen** | ❌ Unsupported by silicon | — | `3.F010 (0x0000, unpopulated)`<br>`4.F010 (0x0000, unpopulated)` | Standard 88X3310 packet generator offsets 3.F010 and 4.F010 are unpopulated (read/write 0x0000). |
| **Copper Hardware PktChk / FCS** | ❌ Unsupported by silicon | — | — | Unpopulated at 3.F010/4.F010. |
| **Copper Deep Line Loopback** | 🔒 NDA-locked / unexposed | — | `4.F003.12`<br>`4.1000.14`<br>`3.0000.14`<br>`3.8000.14`<br>`1.0000.0`<br>`1.C000.14` | Loopback bits latch cleanly without dropping 10G link, but did not loop 10G copper CRPAT frames back to the link partner. |
| **Host SerDes Loopback** | ⚠️ Partial / limited | `Set 4.1000 bit 14 or 4.F003 bit 12` | `4.1000.14`<br>`4.F003.12` | Bits latch cleanly; requires live host SerDes traffic to verify. |
| **Optical SFF-8472 DOM** | ❌ Unsupported by silicon | — | — | Copper PHY; use 3.8042 for live die temp. |

## Chipset Quirks & Notes

- Temperature sensor is at 3.8042 (88E2110 style, (val & 0xFF) - 75 C), NOT 1F.F08C.
- Non-MACsec sibling of Marvell CUX3610; firmware 11.0.1.0 is loaded from external 8-pin SPI NOR flash.
- Standard 88X3310 3.F010/4.F010 packet generator registers are unpopulated.

## Tested Modules Using This Chipset

| Module | Part Number | Bus & Latency | Temp @ 10G | Status |
|---|---|---|---|---|
| [Wiitek SFP-10G-T (rev 1)](../modules/wiitek_sfp-10g-t_cux3510c.md) | `SFP-10G-T (rev 1)` | `rollball` (300–365 ms) | 54 °C die | `bricked_in_0x57_bootloader` |
| [WTTOGTEC (WINTOP) 10G-SFP+-T (80m)](../modules/wttogtec_10g-sfp-t80_cux3510c.md) | `10G-SFP+-T (80m)` | `rollball` (18.5–365 ms) | 36 °C die / 32.4 °C DOM | `active` |
