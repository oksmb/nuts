# Module: QSFPTEK `QT-SFP-10G-T (rev 03)`

> Auto-generated from `db/modules/qsfptek_qt-sfp-10g-t.json`. Do not edit by hand — run `host/sfp_lab.py catalog build`.

- **Module ID:** `qsfptek_qt-sfp-10g-t`
- **Chipset:** [Marvell / Aquantia `AQR113C`](../chipsets/aqr113c.md) (`Unexposed over I2C (physical teardown confirmed AQR113C silicon!)`)
- **PHY Firmware:** `Unexposed over I2C (MCU build stamp on A2h Page 0x20: 'DK06Jul 05 2021')`
- **Form Factor / Media / Reach:** `SFP+` / `copper` / `30 m`
- **Bench Unit Status:** `active` (last tested `2026-12-12`)

## Quirks & Warnings

- **🚨 CRITICAL:** TRAPPED AQR113C! Physical teardown confirmed genuine Marvell/Aquantia AQR113C silicon inside, yet the closed-box 'DK06' MCU (A2h Page 0x20: 'DK06Jul 05 2021') exposes NO I2C 0x56 device and NO RollBall Page 3 bridge (tested FFFFFFFF + 7 common passwords) — locking away all of AQR113C's L1/L2 diagnostic lab! Avoid for Nuts unless reflashing the MCU.
- **ℹ️ INFO:** A0h upper page (bytes 128..255) spoofs a Cisco 1m passive DAC twinax cable ('COPQAA6JAB37-0961-03V03 ... SFP-H10GB-CU1M 09', connector=0x21, OUI 00:40:20, diag_mon_type=0x00), yet 0x51 serves live hidden DOM temp (23.1 C cold -> 45.8 C @ 10G) and Vcc (3.272 V idle -> 3.141 V @ 10G).
- **ℹ️ INFO:** Autonomous 5-speed copper interop (100M/1G/2.5G/5G/10G) works cleanly with 10Gtek AQR113C (10G partner LDPC avg_iter=1.282, 0 errors), but both RX_LOS (always 1) and TX_DIS (ignored) are disconnected from copper link state.

## Hardware, Bus & EEPROM Profile

| Field | Value |
|---|---|
| **A0h Vendor / Part / Rev** | `QSFPTEK` / `QT-SFP-10G-T` / `03` |
| **A0h Serial / Date / OUI** | `QT6230306113` / `230307` / `00:40:20` |
| **I2C Addresses** | `0x50`, `0x51` |
| **Live A2h DOM** | `yes` |
| **Management Protocol** | `sff8472_i2c` @ `0x50/0x51` (0.5–1 ms) |
| **RollBall Config** | `n/a` |
| **Management MCU** | Silicon Labs C8051F392-A-GM (QFN-20, 8-bit 8051, built-in temp sensor & ADC, FW 'DK06Jul 05 2021'; no MDIO bridge exposed) |
| **Thermals** | Idle die: `23.1 °C`, 10G die: `—`, 10G DOM: `45.8 °C`, Vcc: `3.141 V` |
| **`TX_DIS` Pin** | Ignored: asserting TX_DIS=1 does NOT drop an active 10GBASE-T link with AQR113C (AQR 7.0001 stays 0x00AD). |
| **`RS0` / `RS1` Pins** | Kept at 0, 0. |
| **`RX_LOS` / `TX_FAULT`** | RX_LOS: Stays 1 even when copper link is UP at 100M/1G/2.5G/5G/10G (st110=0x02).; TX_FAULT: 0 (normal). |

## Physical Teardown & SWD

| Field | Value |
|---|---|
| **pcb_rev** | 6ST002G |
| **phy_marking** | MARVELL AQrate AQR113C-B1-C (date code 2201, Rev B1) |
| **mcu_marking** | Silicon Labs C8051F392-A-GM (QFN-20, marked 'F392 / ACL007 / 2135'; 50 MHz 8051 with on-chip temp sensor & 10-bit ADC; C2 debug interface) |
| **spi_flash** | GigaDevice GD25Q16E (2x3 mm USON-8, marked 'GD Q5EE 2204', 16-Mbit / 2 MB 3.3V SPI NOR flash holding AQR113C-B1 FW) |
| **xtal_mhz** | 50.0 |
| **buck_count** | 3 |

## Effective Test Capabilities (Inherited from Chipset + Overrides)

| Capability | Status | How to Run | Notes |
|---|---|---|---|
| **Copper Speeds & AN Forcing** | ✅ Verified live | `/usr/bin/python3 host/sfp_lab.py aqr-speed 1g-cap`<br>`/usr/bin/python3 host/sfp_lab.py aqr-speed 100m\|1g\|2.5g\|5g\|10g\|all` | Verified live forcing across 100M, 1G, 2.5G, 5G, and 10G against AQR113C, Marvell CUX3510C, Marvell 88X3310, and 1G GLC-T. |
| **Host SerDes Mode Control (SGMII/2500X/XFI)** | 🔒 NDA-locked / unexposed *(module override)* | `/usr/bin/python3 host/sfp_lab.py aqr-proto --preset nuts-sgmii`<br>`/usr/bin/python3 host/sfp_lab.py aqr-proto --preset xfi-all`<br>`/usr/bin/python3 host/sfp_lab.py aqr-proto --preset usxgmii-all` | Blocked by closed-box 'DK06' MCU (no 0x56 / no RollBall MDIO bridge despite AQR113C silicon inside). |
| **Internal Die Temp Sensor** | ⚠️ Partial / limited *(module override)* | `/usr/bin/python3 host/sfp_lab.py aqr-info` | No MDIO access to 1E.C820, but hidden A2h DOM at 0x51 bytes 96..99 serves live temp (23.1 -> 45.8 C) and Vcc (3.272 -> 3.141 V) despite A0h[92]=0x00. |
| **Active-Link SNR / Skew / Swap** | 🔒 NDA-locked / unexposed *(module override)* | `/usr/bin/python3 host/sfp_lab.py aqr-link --ber-sec 2.0` | Blocked by closed-box 'DK06' MCU (no MDIO bridge). |
| **Active-Link Cable Length** | 🔒 NDA-locked / unexposed *(module override)* | `/usr/bin/python3 host/sfp_lab.py aqr-link --ber-sec 0` | Blocked by closed-box 'DK06' MCU (no MDIO bridge). |
| **LDPC / PCS BER & Histogram** | 🔒 NDA-locked / unexposed *(module override)* | `/usr/bin/python3 host/sfp_lab.py aqr-link --ber-sec 3.0 --json captures/link.json` | Blocked by closed-box 'DK06' MCU (no MDIO bridge). |
| **Basic TDR / VCT (Fault + Dist)** | 🔒 NDA-locked / unexposed *(module override)* | `/usr/bin/python3 host/sfp_lab.py aqr-tdr --json captures/tdr_basic.json` | Blocked by closed-box 'DK06' MCU (no MDIO bridge). |
| **Extended Raw-Waveform TDR** | 🔒 NDA-locked / unexposed *(module override)* | `/usr/bin/python3 host/sfp_lab.py aqr-tdr-wave captures/tdr_wave.json --samples 128 --nvp 0.66`<br>`/usr/bin/python3 host/sfp_lab.py aqr-tdr-wave captures/tdr_matrix.json --matrix` | Blocked by closed-box 'DK06' MCU (no MDIO bridge). |
| **RF Tone Gen & Power Detector** | 🔒 NDA-locked / unexposed *(module override)* | `/usr/bin/python3 host/sfp_lab.py aqr-tone gen A 25.0`<br>`/usr/bin/python3 host/sfp_lab.py aqr-tone detect A 25.0`<br>`/usr/bin/python3 host/sfp_lab.py aqr-tone sweep B --tx-pair A --start-mhz 10 --stop-mhz 250 --step-mhz 25`<br>`/usr/bin/python3 host/sfp_lab.py aqr-dual-sweep /dev/ttyACM0 /dev/ttyACM1 --start-mhz 10 --stop-mhz 250 --step-mhz 25` | Blocked by closed-box 'DK06' MCU (no MDIO bridge). |
| **4-Pair Noise PSD** | 🔒 NDA-locked / unexposed *(module override)* | `/usr/bin/python3 host/sfp_lab.py aqr-psd noise-off captures/noise_off.json --samples 256`<br>`/usr/bin/python3 host/sfp_lab.py aqr-psd noise-on captures/noise_on.json --samples 256` | Blocked by closed-box 'DK06' MCU (no MDIO bridge). |
| **Copper Wire-Speed PktGen** | 🔒 NDA-locked / unexposed *(module override)* | `/usr/bin/python3 host/sfp_lab.py aqr-pktgen mdi --rate 10g --duration 2.0`<br>`/usr/bin/python3 host/sfp_lab.py aqr-dual-bert /dev/ttyACM0 /dev/ttyACM1 --rate 10g --duration 2.0` | Blocked by closed-box 'DK06' MCU (no MDIO bridge). |
| **Copper Hardware PktChk / FCS** | 🔒 NDA-locked / unexposed *(module override)* | `/usr/bin/python3 host/sfp_lab.py aqr-dual-bert /dev/ttyACM0 /dev/ttyACM1 --rate 10g --duration 2.0` | Blocked by closed-box 'DK06' MCU (no MDIO bridge). |
| **Copper Deep Line Loopback** | 🔒 NDA-locked / unexposed *(module override)* | `/usr/bin/python3 host/sfp_lab.py aqr-loopback net-deep --rate 10g`<br>`/usr/bin/python3 host/sfp_lab.py aqr-loopback off` | Blocked by closed-box 'DK06' MCU (no MDIO bridge). |
| **Host SerDes Loopback** | 🔒 NDA-locked / unexposed *(module override)* | `/usr/bin/python3 host/sfp_lab.py aqr-loopback sys-local --rate 10g`<br>`/usr/bin/python3 host/sfp_lab.py aqr-loopback sys-net --rate 10g` | Blocked by closed-box 'DK06' MCU (no MDIO bridge). |
| **Optical SFF-8472 DOM** | ❌ Unsupported by silicon | — | Copper PHY; use 1E.C820 for die temp instead of SFF-8472 optical DOM. |

## Bench Log & Artifacts

- **Tested Link Partners:** 10Gtek ASF-10G2-T (AQR113C)
- **Highlights:** Hilarious plot twist: physical teardown confirmed genuine AQR113C silicon inside, yet the 'DK06Jul 05 2021' MCU exposes zero I2C->MDIO bridge (no 0x56, no RollBall) and ignores TX_DIS/RX_LOS. Works at all 5 copper speeds (100M-10G, partner LDPC 1.282) with hidden live A2h DOM, but unusable for Nuts diagnostics.
- **Backup Directory:** [`backups/qsfptek_qt-sfp-10g-t_initial`](../../../backups/qsfptek_qt-sfp-10g-t_initial/backup.json)
