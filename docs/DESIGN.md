# Nuts — Design & Architecture (Rev C)

Nuts is an Ethernet and optical cable tester for the Flipper Zero and USB-C terminals, built around a single SFP+ cage. A copper or optical SFP/SFP+ module provides the PHY and physical-layer instrumentation; a CH32V307 + YT8531SH co-processor board drives the module, carries gigabit traffic, and runs the test engine; and either the Flipper Zero or a USB-C terminal serves as the front panel.

Hardware schematics, pinouts, BOM, and PCB layout details are in [HARDWARE.md](HARDWARE.md). Tested module and chipset data lives in [sfp-catalog/CATALOG.md](sfp-catalog/CATALOG.md).

**Status:** Rev C hardware is built, brought up, and verified on the bench across copper (10G/5G/2.5G/1G/100M/10M) and optical SFP/SFP+ modules, Flipper Zero control, native Flipper WCH-ISP flashing, USB-C High-Speed CDC-ACM (TUI + CLI), and 2-board coordinated 10G testing.

## 1. Architecture

```
 Flipper Zero                 Nuts Rev C board
┌────────────┐  UART/ISP ┌──────────────┐ RGMII ┌──────────┐ SGMII /  ┌───────────┐
│ front panel│◄─────────►│ CH32V307WCU6 │◄─────►│ YT8531SH │◄────────►│ SFP+ cage │── cable
│ app (.fap) │  5 V ────►│ co-processor │       │ bridge   │ 1000B-X  │ + module  │
└────────────┘           │ gigabit MAC  │────────────────────────────►│           │
                         │ + USB-C HS   │  I²C (EEPROM, DOM, PHY)     └───────────┘
                         │ + 5 RGB LEDs │  & cage control pins
                         └──────────────┘
```

| Block | Part | Role |
|---|---|---|
| **SFP+ Module** | Copper or optical SFP / SFP+ | Performs line negotiation, TDR, SNR/skew, LDPC/BER, RF crosstalk, noise PSD, and (on AQR113C) wire-speed 10G packet generation/loopback. |
| **Co-processor** | WCH **CH32V307WCU6** (QFN-68, 96 MHz RV32IMAC, 256 KB flash / 64 KB RAM as split by the option bytes) | Runs the entire instrument core: SFP/PHY drivers, RGMII gigabit MAC, IPv4 stack, `Run All` suite, 5-LED engine, SLIP wire protocol, USB-C High-Speed CDC-ACM, VT100 TUI, and CLI. |
| **Bridge PHY** | Motorcomm **YT8531SH-CA** (QFN-48) | Bridges the MCU's parallel RGMII bus to the cage's 1.25 GBd SGMII / 1000BASE-X serial lanes. Its pins match the MCU in reverse order for 0-via single-layer RGMII routing, and its 150 ps clock delay steps are auto-calibrated at boot (`rgmii.c`). |
| **Front Panel** | Flipper Zero app (`nuts/`) **or** USB-C TUI/CLI | Menus, live charts, settings, and firmware flashing. All measurement logic lives on the board so both interfaces stay in parity. |

The instrument core (`instrument/`) is OS-free and interrupt-free: tests are plain polling loops that call `inst_yield()` to service UART/USB, SFP hot-plug power sequencing, stop requests, and 30 Hz LED rendering.

## 2. Features & Test Suite

### `Run All` (`suite.c`)
`Run All` adapts automatically to the inserted module and detected far end with minimal link flaps:
1. **Module & chipset discovery:** Reads SFP EEPROM, SFF-8472 DOM, and probes the copper PHY (Clause 22, Clause 45, or RollBall) to build an `NpCaps` capability mask.
2. **Phase A (≤1G bridge link & far-end discovery):** Brings up SGMII / 1000BASE-X once and broadcasts a `0x88B5` peer probe while passively listening for LLDP/CDP:
   - **No link (open/broken cable):** Skips L2/L3 and immediately runs TDR + 200 MSPS waveform + 4×4 TD-NEXT + 6-pair RF NEXT + wideband ADC Noise PSD.
   - **Headless Nuts remote peer:** Runs a 64-frame bidirectional 1G loss burst, then (if both ends have AQR113C) runs a **2-board wire-speed 10G/multi-gig CRPAT BERT + LDPC histogram**: both boards send and count at the same time, then the far end tells its counts at 1G. (The AQR113C's network loopbacks are not used: behind them the far module damages frames by itself, on a good cable, in up to half of all 10 s runs).
   - **Switch / network:** Captures LLDP/CDP, runs DHCP (or static IP), a gateway ping and a DNS lookup, then steps up to multi-gig (2.5G/5G/10G) for full PHY SNR/skew and active-link LDPC/BER.
3. **Conditional TDR:** On healthy linked switch ports, TDR is skipped by default to avoid unnecessary port flaps (configurable to Always in Settings, and automatically triggered on downshifts or bit errors).
4. **Pages:** Each test's result is a page in a `ResultBook`, with a one-line summary of all of them first. The board sends the numbers (`NP_EVT_BER`, `NP_EVT_XTALK`, ...), and the terminal menus and the Flipper each draw them, exactly as they draw the same test run on its own.

There is no grade and no automatic diagnosis. A reading is shown as a number on a scale that marks what healthy and faulty cables read, and the conclusion is the user's.

### Reference ranges (`nuts/proto/nuts_ranges.h`)
Both screens draw their scales from this one table. The marks come from bench cables of known condition measured with an AQR113C, unless noted. They fail no test.

| Reading | Good | Fair | Poor | Measured |
|---|---|---|---|---|
| SNR margin at 10G | 3.0 dB and up | 1.5 to 3.0 | under 1.5 | healthy 3.3 to 6.8, untwisted plug 3.9, Cat5 2.9 |
| Absolute SNR (no margin reported) | 22 dB and up | 20 to 22 | under 20 | healthy 88X3310 22 to 28, BCM84891L 33 to 39 |
| Skew | under 20 ns | 20 to 45 | 45 and up | cable standards allow 45 ns over 100 m |
| Decoder passes a frame at 10G | under 1.7 | 1.7 to 2.0 | 2.0 and up | healthy 1.06 to 1.67, coupler 1.60, Cat5 1.78 |
| Near-end crosstalk, 10 MHz | under -40 dBm | -40 to -25 | -25 and up | control -60, untwisted plug -55, split pair -9 |
| Near-end crosstalk, 100 MHz | under -26 dBm | -26 to -16 | -16 and up | control -32, untwisted plug -24, split pair -11 |
| Near-end crosstalk, 250 MHz | under -21 dBm | -21 to -15 | -15 and up | control -27, untwisted plug -25, split pair -13 |
| Noise, ADC counts RMS | under 80 | 80 to 150 | 150 and up | quiet bench 0.5 to 4; the upper marks are estimates |
| PHY temperature | under 75 C | 75 to 90 | 90 and up | 40 to 75 is usual in an open cage |
| Received light | the module's low warning and up | down to its low alarm | under it | never laxer than the least IEEE 802.3 allows: 10GBASE-SR -9.9 dBm, LR -14.4, ER -15.8, 1000BASE-SX -17, LX -19 (poor 4 dB lower) |

### On-Demand Single Tests (`Run 1`)
Filtered automatically to the capabilities of the inserted module:
- **Link Status:** Live speed, duplex, partner abilities, MDI/MDI-X, master/slave, downshift, cable length estimate, skew, polarity/swap, SNR margin, host interface (`XFI`/`SGMII`), and optical DOM.
- **TDR:** Built-in PHY TDR plus (on AQR113C) the 200 MSPS echo waveform of each pair. The launch pulse is the first edge, not the largest value: the hybrid cancels most of the launch, so an open end's echo is often larger. The module's pulse is negative: an open end returns it as it is, a short or a good far port turned over. The plot shows that as more ohms (up) or fewer (down); a good end therefore points down. The end is the largest echo (or a farther one at least a third of it). An end within some 7 m must also come back at least as strong as all before it, because the launch swings back and rings: on 2 and 3 ft cables, where only that ringing is seen, a good pair has no length. A good pair much shorter than two others that agree has none either: there a coupler returned more than the end. Smaller echoes on the way are only drawn: naming them as joints was tried and dropped, as couplers mostly reflect too little and what was named was often none. The waveform refines the built-in test's distances and fills in good pairs' lengths, but never changes its verdicts. The plot stops shortly after the end. The zero point (`AQR_TDR_ZERO_X100`) was set with one 10 ft cable, which reads 2.6 to 3.4 m on its four pairs. Longer chains were tried but never measured with a tape: five 10 ft cables with four couplers read 55 to 59 ft, and a chain of about 70 ft read 67 to 73 ft, into a nuts and into a router's port.
- **BER / LDPC:** Live PHY error counters or AQR113C clear-on-read LDPC Iteration 1–8 histogram & CRC-8. The AQR113C counts only at 2.5G and up, the 88E1111 at 100M and 1G; at other speeds the test says that there is no counter.
- **Packet Loss:** Continuous 1514-byte bidirectional L2 echo test against a remote Nuts peer (bounded 4-frame window; ~57 Mbit/s one-way / ~114 Mbit/s bidirectional across both 96 MHz MCUs, attributing drops per direction plus far-end PHY errors).
- **10G BERT:** Coordinated 2-board wire-speed CRPAT packet generator + hardware FCS check (AQR113C).
- **Crosstalk:** Single-ended 6-pair RF NEXT scan at 10, 25, 50, 75, 100, 150, 200 and 250 MHz. (Run All takes three of them; the 2-board Insertion Loss and FEXT/ELFEXT sweep runs in LLM Dump.)
- **Noise:** 4-pair wideband receiver ADC noise floor (TX off) for EMI/RFI detection.
- **Switch Info, IP / DHCP, Ping, External IP, Sniffer, Port Blinker, Remote.**
- **Remote:** the far end for another nuts. A board alone on USB power becomes one by itself after 5 s. While no data gets through, it checks that the module still has its data side set for 1G, which an AQR113C forgets when it restarts, and sets it again.
- **DNS:** looks `example.com` up at each configured server. *Unknown name* means that the server works but does not resolve Internet names (usual on closed networks), so it is not a failure; *Server error* and *No answer* are.
- **Watch (`watch.c`):** looks at the link every 100 ms until stopped, and at the error counters, margin and temperature every second. It keeps the last 12 events with their times, and a log of the whole run in at most 60 steps: when the log is full, its steps double in length and two are merged, keeping every drop, every error and the lowest margin. A drop shorter than 100 ms can be missed; a copper link takes a second or more to come back, so this concerns fiber.

### VLAN and 802.1X
- **VLAN tag:** with a tag set, the network tests send tagged frames and take only frames with that tag. Switch Info and the sniffer always see every frame as it came. If a switch announces the chosen VLAN as the port's untagged one, a failed DHCP says so.
- **802.1X:** a port that wants a login asks for an identity by itself (EAPOL), which every test notices. When the network gives no answer, the board sends an EAPOL-Start, at most twice, to find out whether that is the reason. It never logs in, and Switch Info only listens.

### Saved results (`nuts/proto/nuts_report.c`)
One generator writes every result as plain text, a value a line. The Flipper saves that in `/ext/apps_data/nuts/results/`, and the terminal prints it to copy. A running Watch is saved after 1 minute, then every 10 minutes, within 30 s of a new event, and when it ends.
- **LLM Dump (USB only):** Deep capture that runs *every* supported test (including 2-board BERT, 2-board IL/FEXT, 4×64 TDR waveforms, 4×4 TD-NEXT, 6-pair RF NEXT, and Noise PSD) and streams an ANSI-free plaintext prompt with hardware interpretation context for external LLM troubleshooting.

### 5-LED Status Bar & Boot Animations (`leds.c`)
Five Würth `1312020030000` addressable RGB LEDs (`D1–D5`) sit left-to-right mirroring data flow across the board:
- **D1 (Controller):** Red = headless remote peer (breathing when synced with a master Nuts); Orange = Flipper connected; Teal = USB connected.
- **D2 (Job):** Green = idle; breathing Blue = actively testing / serving.
- **D3 (U1 ↔ U2 RGMII):** Green = 1G clean; Amber = 100M / degraded; breathing Amber = crystal fallback; Red = bridge/MAC fault.
- **D4 (U2 ↔ SFP Cage & SerDes):** Off = cage unpowered; White = empty cage; Red = I2C/overcurrent fault; breathing Amber = module booting; Green = SGMII/1000BASE-X up; Violet = >1G direct PHY bypass; Amber = standby/idle.
- **D5 (External Link Speed, ROYGBIV):** Off = no link / standby; Red = 10M; Orange = 100M; Yellow = 1G; Green = 2.5G; Blue = 5G; Violet = 10G.

Six selectable boot animations (`Blocks`, `Scanner` [default], `Aurora`, `Collide`, `Sparkle`, `Warp`, plus `Random`) and brightness (`16/255` default) persist in the last 4 KB NV flash page (`0x0803F000`).

### Idle Low-Power Standby & Hot-Plug Safety
- Empty cages stay unpowered; newly inserted modules debounce 150 ms before U4 (`TPS2553`) soft-starts the 3.3 V rail and idle background probing automatically updates the Flipper Home screen.
- A link of 1G or less stays up for 5 minutes after a test (adjustable: Settings, or `hold` in `NpSettings`), so the next test starts at once instead of negotiating again. A multi-gig link, which heats the module, drops after 15 s. Then copper PHYs enter IEEE `BMCR_PDOWN` standby and optical modules assert `TX_DISABLE`. `Remote` stays awake.

## 3. Supported SFP / SFP+ Chipsets & Safety Guards

Full test data for 21 real modules is cataloged in [sfp-catalog/CATALOG.md](sfp-catalog/CATALOG.md).

| Chipset / Family | Management Bus | Supported Diagnostics in Nuts |
|---|---|---|
| **AQR113C** *(recommended)* | RollBall (`0x51` p3) | Full suite: 10M–10G AN, auto-SGMII ≤1G (IP/peer), SNR margin/min/abs, 0.1 ns skew, active length, die temp, built-in TDR, 200 MSPS 4×4 waveform TDR & TD-NEXT, LDPC Iter1–8 histogram, 6-pair RF NEXT, Noise PSD, 2-board 10G CRPAT BERT & IL/FEXT. |
| **BCM84891L (Rev B0)** | RollBall (`0x51` p3) | 10M–10G PHY link, partner abilities, SNR/skew, die temp, built-in TDR, PHY BER. Host SerDes stays XFI (PHY-only, no 1G SGMII bridge). On Rev C the 10Gtek `ASF-10G-T80` modules with this chip do not work reliably: register reads lose bits, possibly because the board's 3.3 V runs slightly high. The Wiitek `UF-RJ45-10G-100` does work, slowly. |
| **Marvell 88X3310** | Direct C45 (`0x56` R/W bit 5) | 10M–10G link, auto-SGMII ≤1G (IP/peer), absolute SNR, die temp, PHY BER. (TDR/L1 lab NDA-locked.) |
| **Marvell 88E1111** | Direct C22 (`0x56`) | Full 1G suite: 10/100/1G SGMII, IP/peer, downshift, length class, skew/polarity/swap, VCT TDR, BER. |
| **Marvell CUX3510C** | RollBall (`0x51` p3) | 10M–10G link, die temp, basic status. Protected by the **`*.xx64` RollBall guard** (`sfp.c`) which blocks writes to register low-byte `0x64` that otherwise lock `V10/csww` ODM MCUs into persistent IAP bootloader `0x57`. |
| **SFF-8472 Optical (1G / 10G)** | I²C `0x50` / `0x51` | 1000BASE-X link (up to 1G bridge limit), RX_LOS, IP/peer loss, and live SFF-8472 DOM (including auto-detection of hidden DOM when `A0h[92]` bit 6 is cleared). |
| **Opaque Copper / No-DOM** | `0x50` only (or none) | 1000BASE-X / link & traffic fallback when possible; safe handling of raw AT24C08 EEPROMs (never writes `0x51` on non-RollBall modules) and bricked modules. |

## 4. Wire Protocol, USB Interfaces & Flipper Flasher

- **SLIP + CRC-16 protocol, version 2 (`nuts/proto/nuts_proto.h`):** Runs over Flipper UART (230400 baud) or USB-C CDC-ACM, on both at once if both are connected: test events go to whichever started the test, settings and module changes to both. Each test's result is a struct of its own.
- **Shared by both screens (`nuts/proto/`):** test names and lists, settings and their choices, reference ranges, result handling, summary lines and number formats, so the Flipper and the terminal menus cannot drift apart.
- **Settings** live in the board's flash (`NpSettings`). The Flipper keeps a copy on its SD card for use without a board.
- **Terminal menus (`instrument/tui.c`):** What a terminal gets on opening the USB port. Drawn on a virtual screen (`term.c`) that sends only the cells that changed. `q` on the first screen, or `Ctrl-]`, goes to the `nuts>` command line; `tui` comes back.
- **Flipper-native CH32V307 WCH-ISP Flasher (`nuts/wch_isp.c`):** Uses Flipper pins 6 (`BOOT0`), 7 (`NRST`), and 13/14 (`USART1` @ 115200 8N1) to identify, verify Flash/RAM split (`SRAM_CODE_MODE`), erase, program, and verify a `.bin` straight from the Flipper SD card (`/ext/apps_data/nuts/nuts.bin`) — proven on blank factory CH32V307WCU6 boards.

## 5. Repository Layout

```
nuts/                 Flipper Zero app (.fap): scenes, views, settings, WCH-ISP flasher
  proto/              Shared with the board: wire protocol, options, ranges, results, formats
instrument/           Portable, OS-free instrument core:
  inst.c, inst_tests.c  Main loop, hot-plug/standby manager, single tests, remote peer
  suite.c               Capability-aware Run All, Deep Dump, ResultBook, LLM prompt
  watch.c               The Watch test and its log
  settings.c            The settings in the board's flash
  aqr_diag.c, peer_ctrl.c  AQR113C L1 lab engine & 2-board 0x88B5 remote-control protocol
  sfp.c, phy.c, bridge.c, rgmii.c  SFP/I2C/RollBall, multi-chipset PHYs, YT8531SH & RGMII cal
  leds.c, console.c     5-LED engine, command line
  tui.c, term.c         Terminal menus and their virtual screen
  net/                IPv4 stack (DHCP, ARP, ICMP, DNS, STUN), LLDP/CDP, sniffer, L2 reflector
fw/ch32v307/          Rev C HAL, 96 MHz clock setup, polled USBHS CDC-ACM, linker script, Makefile
hardware/kicad/       KiCad 10 schematic, Rev C PCB (layout5.py), DRC/SI/fab scripts
hardware/fab/         Ready-to-order JLCPCB Rev C gerbers, BOM, CPL, and assembly PDFs
tests/                Host ASan/UBSan test suite (see section 6) & sim_board
tools/                nuts_cli.py (binary protocol CLI), nuts_term.py (types console commands), flipper.py
                      (drives and flashes from the Flipper), tui_shot.py (pictures of the menus), make_release.sh
release/              Ready-built Rev C firmware (.bin/.hex) and Flipper app (.fap) + SHA-256
docs/                 DESIGN.md, HARDWARE.md, BUILDANDFLASH.md, SCREENSHOTS.md, bom.csv, and sfp-catalog/ (21 tested modules)
```

## 6. Verification Status

| Subsystem | Verification |
|---|---|
| **Rev C PCB & bring-up** | Built via JLCPCB 4-layer Economic PCBA; 25 MHz crystal, 96 MHz PLL, YT8531SH RGMII 1G calibration & 48/48 loopback, USB-C HS CDC-ACM, TPS2553 current-limited cage power, and 5× Würth RGB LEDs verified on real boards. |
| **Multi-module hardware matrix** | Verified live on Rev C across AQR113C, BCM84891L, 88X3310, 88E1111, CUX3510C, optical SFF-8472 (DOM & no-DOM), opaque 1G copper, and bricked modules. |
| **2-Board 10G & cable fault suite** | Verified live between two Rev C boards: 10G link/LDPC/CRPAT wire-speed BERT, 1G loss (~57 Mbit/s round-trip), 2-board IL/FEXT, 200 MSPS waveform TDR, and purposefully malformed bench cables (split pairs, miswires, couplers, opens, shorts, legacy Cat5) detected cleanly. |
| **Flipper app & native flasher** | Builds warning-free with `ufbt` (`APPCHK` PASS, API 88.2); live charts, pagination, scroll preservation, and blank-board WCH-ISP flashing verified on Flipper Zero. |
| **Firmware 1.0.6 on hardware** | AQR113C, two boards over a 70 ft chain of cables and couplers: Run All, TDR, Link, BER, 10G BERT, Crosstalk, Noise and Watch, and Run All over 7 ft, with 0 bit errors and 0 bad frames of about 8.2 million each way. 88E1111 (Cisco `SP7041-E`), two boards: Run All, Link, TDR (good and open cable), BER and Watch at 1G, Packet Loss at 1G, 100M and 10M. Both modules on a home router with DHCP: Run All, TDR, IP Config, Ping, DNS, External IP, Sniffer and Watch. Not repeated with 1.0.6: optical modules, the other copper chipsets, faulty cables, tagged VLANs, and a Watch of more than a minute. |
| **Firmware footprint** | 1.0.6: about 208 KB of 252 KB flash and 58 KB of 64 KB RAM including the 8 KB stack, with the 256 KB + 64 KB option-byte split. A board set to 32 KB RAM cannot run it, and the Flipper's flasher refuses it. |
| **Host test suite** | `test_main`, `test_usb` and `test_cli.py` pass under ASan + UBSan, including the TDR analysis on captures from real hardware. |
