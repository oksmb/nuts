# Module: 10Gtek `ASF-10G2-T`

> Auto-generated from `db/modules/10gtek_asf-10g2-t.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Module ID:** `10gtek_asf-10g2-t`
- **Chipset:** [Marvell / Aquantia `AQR113C`](../chipsets/aqr113c.md) (`0x31C31C12`)
- **PHY Firmware:** `5.5.6 (v5.5.6 Marvell Standard XFI-All 112220 23:19:21)`
- **Form Factor / Media / Reach:** `SFP+` / `copper` / `30 m`
- **Bench Unit Status:** `active` (last tested `2026-12-05`)

## Quirks & Warnings

- **⚠️ WARNING:** TX_DIS (PB15) hard-resets the AQR113C PHY; keep TX_DIS=0 during all MDIO operations.
- **ℹ️ INFO:** I2C 0x56 is a 64-byte big-endian byte-addressed shadow of MMD 1 regs 0x0000..0x001F (stride-1 C22 reads appear shifted by 1 byte).
- **ℹ️ INFO:** Runs hot (~85-89 C die in still bench air at 10G); normal for an uncooled 30m 10GBASE-T SFP+, just hot to touch.

## Hardware, Bus & EEPROM Profile

| Field | Value |
|---|---|
| **A0h Vendor / Part / Rev** | `OEM` / `SFP-10G-T` / `02` |
| **A0h Serial / Date / OUI** | `CSY101P71938` / `250703` / `00:90:65` |
| **I2C Addresses** | `0x50`, `0x51`, `0x56` |
| **Live A2h DOM** | `no` |
| **Management Protocol** | `rollball` @ `0x51` (3–10 ms) |
| **RollBall Config** | `rb cfg 1500 250 1` |
| **Management MCU** | unknown (page 3 tail '04 00 csww'; rock-solid, immune to *.xx64) |
| **Thermals** | Idle die: `27.1 °C`, 10G die: `87.7 °C`, 10G DOM: `—`, Vcc: `—` |
| **`TX_DIS` Pin** | Hardwired to AQR113C hardware RESET_N (high -> MDIO reads 0xFFFF, I2C stays alive; low -> clean ~1 s SPI reboot). Use MDIO 1.0009.0 for soft TX disable. |
| **`RS0` / `RS1` Pins** | Must stay 0, 0 (high squelches host TX; does not change AQR SerDes registers). |
| **`RX_LOS` / `TX_FAULT`** | RX_LOS: High when host SerDes has no signal; functional.; TX_FAULT: 0 (normal). |

## Effective Test Capabilities (Inherited from Chipset + Overrides)

| Capability | Status | How to Run | Notes |
|---|---|---|---|
| **Copper Speeds & AN Forcing** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-speed 1g-cap`<br>`/usr/bin/python3 host/sfp_lab.py aqr-speed 100m\|1g\|2.5g\|5g\|10g\|all` | Verified live forcing across 100M, 1G, 2.5G, 5G, and 10G against AQR113C, Marvell CUX3510C, Marvell 88X3310, and 1G GLC-T. |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-proto --preset nuts-sgmii`<br>`/usr/bin/python3 host/sfp_lab.py aqr-proto --preset xfi-all`<br>`/usr/bin/python3 host/sfp_lab.py aqr-proto --preset usxgmii-all` | 10M/100M/1G -> SGMII+AN (0x004B) verified active (4.E812=0x5130/0x5230, txRdy=1); 2.5G -> 2500BASE-X (0x0044); 5G/10G -> XFI/USXGMII. Never assign SGMII to >1G slots (forces host OFF 0x0048). |
| **Internal Die Temp Sensor** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-info` | High-resolution 1/256 C live die sensor; stabilizes ~85-89 C in still bench air at 10G. |
| **Active-Link SNR / Skew / Swap** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-link --ber-sec 2.0` | Works at 2.5G, 5G, and 10G. Skew LSB scales with baud rate: 1.25 ns @ 10G, 2.50 ns @ 5G, 5.00 ns @ 2.5G. |
| **Active-Link Cable Length** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-link --ber-sec 0` | 10G-ONLY! Accurate at 10G (verified 7 m on 22 ft, 8 m on 25 ft); reads invalid values at 5G/2.5G/1G (use TDR below 10G). |
| **LDPC / PCS BER & Histogram** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-link --ber-sec 3.0 --json captures/link.json` | Works at 2.5G (1.56 Mfps), 5G (3.13 Mfps), and 10G (3.13 Mfps). Clearly separates good Cat6 (5.7% iter-2) from tired Cat5e (9.5% iter-2). |
| **Basic TDR / VCT (Fault + Dist)** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-tdr --json captures/tdr_basic.json` | Requires Mode 2 (200 Mbaud) on AQR113C B0/B1; Modes 0/1 are silently rejected by FW v5.5.6. Runs ~5.5 s idle or ~11.2 s from active link and auto-relinks afterward. |
| **Extended Raw-Waveform TDR** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-tdr-wave captures/tdr_wave.json --samples 128 --nvp 0.66`<br>`/usr/bin/python3 host/sfp_lab.py aqr-tdr-wave captures/tdr_matrix.json --matrix` | 16-step 4x4 TX->RX matrix of 1024 signed int32 samples at 200 MSPS (5.0 ns / ~0.495 m per sample @ NVP 0.66). Sub-foot accuracy (22.0-22.6 ft on 22 ft cable; 24.3-24.8 ft on ~25 ft cable). |
| **RF Tone Gen & Power Detector** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-tone gen A 25.0`<br>`/usr/bin/python3 host/sfp_lab.py aqr-tone detect A 25.0`<br>`/usr/bin/python3 host/sfp_lab.py aqr-tone sweep B --tx-pair A --start-mhz 10 --stop-mhz 250 --step-mhz 25`<br>`/usr/bin/python3 host/sfp_lab.py aqr-dual-sweep /dev/ttyACM0 /dev/ttyACM1 --start-mhz 10 --stop-mhz 250 --step-mhz 25` | 0.78-400 MHz single-ended NEXT sweeps and 2-board Insertion Loss + FEXT/ELFEXT sweeps verified live. Must toggle bit 0 (0->1) on 1E.0311 to latch a new frequency. |
| **4-Pair Noise PSD** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-psd noise-off captures/noise_off.json --samples 256`<br>`/usr/bin/python3 host/sfp_lab.py aqr-psd noise-on captures/noise_on.json --samples 256` | Captures 1024 signed int16 ADC samples per pair A..D. RFI PSD (ext=1) returns flat -512 (5th common-mode pin unpopulated on AQR113C). |
| **Copper Wire-Speed PktGen** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-pktgen mdi --rate 10g --duration 2.0`<br>`/usr/bin/python3 host/sfp_lab.py aqr-dual-bert /dev/ttyACM0 /dev/ttyACM1 --rate 10g --duration 2.0` | Wire-speed Ethernet CRPAT generator verified at ~820k-906k fps @ 10G and ~179k-182k fps @ 1G. |
| **Copper Hardware PktChk / FCS** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-dual-bert /dev/ttyACM0 /dev/ttyACM1 --rate 10g --duration 2.0` | Verified 1,809,073 good frames / 0 FCS errors @ 10G and 179k frames / 0 errors @ 1G. |
| **Copper Deep Line Loopback** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-loopback net-deep --rate 10g`<br>`/usr/bin/python3 host/sfp_lab.py aqr-loopback off` | FW-managed deep network loopback keeps copper link UP with zero drop and loops wire-speed 10G and 1G frames back with 0 FCS errors. |
| **Host SerDes Loopback** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-loopback sys-local --rate 10g`<br>`/usr/bin/python3 host/sfp_lab.py aqr-loopback sys-net --rate 10g` | FW-managed host-side loopbacks supported via 04.C444 and confirmed echoed in 1E.C888. |
| **Optical SFF-8472 DOM** | ❌ Unsupported by silicon | — | Copper PHY; use 1E.C820 for die temp instead of SFF-8472 optical DOM. |

## Bench Log & Artifacts

- **Tested Link Partners:** 10Gtek ASF-10G2-T, Wiitek SFP-10G-T, Generic CISCO-OEM 88X3310, Generic 1G GLC-T
- **Highlights:** All 14 copper L1/L2 diagnostic & control features verified live on unmodified stock FW v5.5.6, including 1.81M-frame 0-error 10G loopback BERT and 10-395 MHz dual-board IL/ELFEXT sweeps.
- **Backup Directory:** [`backups/10gtek_initial`](../../../backups/10gtek_initial/backup.json)
- **Captures:** [`10gtek_tdr_unplugged.json`](../../../captures/10gtek_tdr_unplugged.json), [`22ft_open_basic.json`](../../../captures/22ft_open_basic.json), [`22ft_open_4pair.json`](../../../captures/22ft_open_4pair.json), [`22ft_term10g_basic.json`](../../../captures/22ft_term10g_basic.json), [`22ft_term10g_4pair.json`](../../../captures/22ft_term10g_4pair.json), [`22ft_10g_link.json`](../../../captures/22ft_10g_link.json), [`25ft_open_basic.json`](../../../captures/25ft_open_basic.json), [`25ft_open_4pair.json`](../../../captures/25ft_open_4pair.json), [`25ft_tired_link.json`](../../../captures/25ft_tired_link.json), [`25ft_noise_psd_txon.json`](../../../captures/25ft_noise_psd_txon.json), [`25ft_tone_sweep_aa.json`](../../../captures/25ft_tone_sweep_aa.json), [`25ft_tone_sweep_ab.json`](../../../captures/25ft_tone_sweep_ab.json), [`dual_22ft_cat6_il_fext.json`](../../../captures/dual_22ft_cat6_il_fext.json), [`dual_25ft_cat5e_il_fext.json`](../../../captures/dual_25ft_cat5e_il_fext.json), [`dual_2p5g_link.json`](../../../captures/dual_2p5g_link.json), [`dual_5g_link.json`](../../../captures/dual_5g_link.json)
