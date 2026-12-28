# Chipset: Marvell / Aquantia `AQR113C`

> Auto-generated from `db/chipsets/aqr113c.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Chipset ID:** `aqr113c`
- **Family:** Aquantia Gen4 10GBASE-T
- **PHY ID:** `0x31C31C12` (mask `0xFFFFFC00`)
- **Supported Speeds:** `10M`, `100M`, `1G`, `2.5G`, `5G`, `10G`
- **Process / Power:** 14 nm, ~2.1-2.4 W @ 10G (runs hot ~85-89 C in still air)
- **Linux Driver:** `drivers/net/phy/aquantia/aquantia_main.c`
- **Nuts Verdict:** ⭐ Primary (Recommended)

## Summary

Undisputed primary target for Nuts. Public Aquantia SDKs (qca-ssdk, Microchip mesa/mepa/aqr) unlock full L1 cable lab diagnostics (200 MSPS raw TDR waveforms, 0.78-400 MHz RF tone gen/detect, Noise PSD, LDPC Iter 1-8 histogram, wire-speed 10G/1G CRPAT BERT) plus deterministic per-speed host SerDes switching on unmodified stock firmware v5.5.6.

## Test & Capability Matrix (How to Run)

| Capability | Status | How to Run / Recipe | Key Registers | Notes |
|---|---|---|---|---|
| **Copper Speeds & AN Forcing** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-speed 1g-cap`<br>`/usr/bin/python3 host/sfp_lab.py aqr-speed 100m\|1g\|2.5g\|5g\|10g\|all` | `7.0010 (10/100 AN)`<br>`7.0020 (2.5G/5G/10G AN)`<br>`7.C400 (1G/2.5G/5G vendor AN)`<br>`7.0000=0x3200 (restart AN)`<br>`7.C800 (AN conn status)` | Verified live forcing across 100M, 1G, 2.5G, 5G, and 10G against AQR113C, Marvell CUX3510C, Marvell 88X3310, and 1G GLC-T. |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-proto --preset nuts-sgmii`<br>`/usr/bin/python3 host/sfp_lab.py aqr-proto --preset xfi-all`<br>`/usr/bin/python3 host/sfp_lab.py aqr-proto --preset usxgmii-all` | `1E.0000 bit 11 (uP stall during edit)`<br>`1E.0310 (10M)`<br>`1E.031B (100M)`<br>`1E.031C (1G)`<br>`1E.031D (2.5G)`<br>`1E.031E (5G)`<br>`1E.031F (10G)`<br>`4.E812 (active host SerDes status)` | 10M/100M/1G -> SGMII+AN (0x004B) verified active (4.E812=0x5130/0x5230, txRdy=1); 2.5G -> 2500BASE-X (0x0044); 5G/10G -> XFI/USXGMII. Never assign SGMII to >1G slots (forces host OFF 0x0048). |
| **Internal Die Temp Sensor** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-info` | `1E.C820 (signed int16 / 256.0 C)` | High-resolution 1/256 C live die sensor; stabilizes ~85-89 C in still bench air at 10G. |
| **Active-Link SNR / Skew / Swap** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-link --ber-sec 2.0` | `1.0082 (pair swap & polarity)`<br>`1.0083 (local/partner TX backoff, -2 dB/step)`<br>`1.0085..1.0088 (Op SNR, (v-0x8000)/10 dB)`<br>`1.0089..1.008C (Min SNR)`<br>`1.0091..1.0092 (signed 7-bit skew vs A)` | Works at 2.5G, 5G, and 10G. Skew LSB scales with baud rate: 1.25 ns @ 10G, 2.50 ns @ 5G, 5.00 ns @ 2.5G. |
| **Active-Link Cable Length** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-link --ber-sec 0` | `1E.C884[7:0] (meters)` | 10G-ONLY! Accurate at 10G (verified 7 m on 22 ft, 8 m on 25 ft); reads invalid values at 5G/2.5G/1G (use TDR below 10G). |
| **LDPC / PCS BER & Histogram** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-link --ber-sec 3.0 --json captures/link.json` | `3.E810..E811 (CRC-8 err)`<br>`3.E820..E821 (uncorr LDPC)`<br>`3.E840..E84C (clear-on-read Iter 1-8 histogram)` | Works at 2.5G (1.56 Mfps), 5G (3.13 Mfps), and 10G (3.13 Mfps). Clearly separates good Cat6 (5.7% iter-2) from tired Cat5e (9.5% iter-2). |
| **Basic TDR / VCT (Fault + Dist)** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-tdr --json captures/tdr_basic.json` | `1E.C470 = (orig & ~0xE013) \| 0x0012 (Mode 2 = 200 Mbaud)`<br>`1E.C831.F (uPBusy)`<br>`1E.C800 (pair fault nibbles)`<br>`1E.C801/C803/C805/C807 (meters)` | Requires Mode 2 (200 Mbaud) on AQR113C B0/B1; Modes 0/1 are silently rejected by FW v5.5.6. Runs ~5.5 s idle or ~11.2 s from active link and auto-relinks afterward. |
| **Extended Raw-Waveform TDR** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-tdr-wave captures/tdr_wave.json --samples 128 --nvp 0.66`<br>`/usr/bin/python3 host/sfp_lab.py aqr-tdr-wave captures/tdr_matrix.json --matrix` | `1E.C470 = 0x8E16 (Mode 2 + ext=1)`<br>`1E.C802/C804 (DRAM ptr 0x3FFF9690)`<br>`1E.0200..0205 (DRAM mailbox burst)` | 16-step 4x4 TX->RX matrix of 1024 signed int32 samples at 200 MSPS (5.0 ns / ~0.495 m per sample @ NVP 0.66). Sub-foot accuracy (22.0-22.6 ft on 22 ft cable; 24.3-24.8 ft on ~25 ft cable). |
| **RF Tone Gen & Power Detector** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-tone gen A 25.0`<br>`/usr/bin/python3 host/sfp_lab.py aqr-tone detect A 25.0`<br>`/usr/bin/python3 host/sfp_lab.py aqr-tone sweep B --tx-pair A --start-mhz 10 --stop-mhz 250 --step-mhz 25`<br>`/usr/bin/python3 host/sfp_lab.py aqr-dual-sweep /dev/ttyACM0 /dev/ttyACM1 --start-mhz 10 --stop-mhz 250 --step-mhz 25` | `1E.0311 (Tone Gen: bits 12:4 = freq bin * 0.78125 MHz, bits 2:1 = pair, bit 0 = en)`<br>`1E.0312 (Tone Det config)`<br>`1E.0313[7:0] (signed 0.5 dBm power)` | 0.78-400 MHz single-ended NEXT sweeps and 2-board Insertion Loss + FEXT/ELFEXT sweeps verified live. Must toggle bit 0 (0->1) on 1E.0311 to latch a new frequency. |
| **4-Pair Noise PSD** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-psd noise-off captures/noise_off.json --samples 256`<br>`/usr/bin/python3 host/sfp_lab.py aqr-psd noise-on captures/noise_on.json --samples 256` | `1E.C470 = 0xCE16 (ext=2 TX-off) or 0xEE16 (ext=3 TX-on)`<br>`1E.C802/C804 (DRAM ptr 0x3FFFB770)` | Captures 1024 signed int16 ADC samples per pair A..D. RFI PSD (ext=1) returns flat -512 (5th common-mode pin unpopulated on AQR113C). |
| **Copper Wire-Speed PktGen** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-pktgen mdi --rate 10g --duration 2.0`<br>`/usr/bin/python3 host/sfp_lab.py aqr-dual-bert /dev/ttyACM0 /dev/ttyACM1 --rate 10g --duration 2.0` | `04.C444 (request, e.g. 0x0023=10G MDI, 0x0022=1G MDI)`<br>`1E.C888 (active echo)`<br>`3.C820..C821 (10G TX count)` | Wire-speed Ethernet CRPAT generator verified at ~820k-906k fps @ 10G and ~179k-182k fps @ 1G. |
| **Copper Hardware PktChk / FCS** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-dual-bert /dev/ttyACM0 /dev/ttyACM1 --rate 10g --duration 2.0` | `3.E812..E815 (10G PCS RX good/err)`<br>`4.D817/4.D815 (PHYXS hardware FCS good/err)`<br>`1D.D292..D295 (1G GbE 26-bit RX/err)` | Verified 1,809,073 good frames / 0 FCS errors @ 10G and 179k frames / 0 errors @ 1G. |
| **Copper Deep Line Loopback** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-loopback net-deep --rate 10g`<br>`/usr/bin/python3 host/sfp_lab.py aqr-loopback off` | `04.C444 = 0x1803 (10G net-deep) / 0x1802 (1G net-deep)`<br>`1E.C888 (active echo)` | FW-managed deep network loopback keeps copper link UP with zero drop and loops wire-speed 10G and 1G frames back with 0 FCS errors. |
| **Host SerDes Loopback** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-loopback sys-local --rate 10g`<br>`/usr/bin/python3 host/sfp_lab.py aqr-loopback sys-net --rate 10g` | `04.C444`<br>`1E.C888` | FW-managed host-side loopbacks supported via 04.C444 and confirmed echoed in 1E.C888. |
| **Optical SFF-8472 DOM** | ❌ Unsupported by silicon | — | — | Copper PHY; use 1E.C820 for die temp instead of SFF-8472 optical DOM. |

## Chipset Quirks & Notes

- AQR113C B0/B1 FW v5.5.6 requires 1E.C470 bits 1:0 = 2 (Mode 2 = 200 Mbaud) for both Basic and Extended TDR; Modes 0 and 1 are silently rejected.
- Hardware DRAM mailbox CRC (1E.0201) only accumulates on writes and stays 0x0000 on reads.
- 1E.0311 Tone Generator only latches a new frequency/pair on a 0 -> 1 transition of bit 0.
- Active cable length estimate (1E.C884) is ONLY valid at 10GBASE-T; ignore it at 5G/2.5G/1G.
- 1GBASE-T frame counters live in MMD 0x1D GbE (1D.D292..D295), not 10G PCS MMD 3.

## Tested Modules Using This Chipset

| Module | Part Number | Bus & Latency | Temp @ 10G | Status |
|---|---|---|---|---|
| [10Gtek ASF-10G2-T](../modules/10gtek_asf-10g2-t.md) | `ASF-10G2-T` | `rollball` (3–10 ms) | 87.7 °C die | `active` |
| [QSFPTEK QT-SFP-10G-T (rev 03)](../modules/qsfptek_qt-sfp-10g-t.md) | `QT-SFP-10G-T (rev 03)` | `sff8472_i2c` (0.5–1 ms) | 23.1 °C idle / 45.8 °C DOM | `active` |
