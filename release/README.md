# Nuts 1.0.6 — ready-built firmware for Rev C

Built by `tools/make_release.sh`. For Rev C boards (CH32V307WCU6 + Motorcomm YT8531SH bridge + 5 RGB LEDs).

| File | What it is |
|---|---|
| `nuts-board-1.0.6.bin` | Raw board firmware binary (flash at `0x08000000`; also used by the Flipper's built-in flasher). |
| `nuts-board-1.0.6.hex` | Same board firmware in Intel HEX format (for `wlink` / WCH-LinkUtility / `wchisp`). |
| `nuts-1.0.6.fap` | Flipper Zero app (stock official firmware, API 88.2). |

## Installing the Flipper app

Copy `nuts-1.0.6.fap` to `SD Card/apps/GPIO/` (via qFlipper or SD reader) and open **Apps → GPIO → Nuts**.

## Flashing the board

### Option 1 — Straight from the Flipper Zero (no programmer needed)

1. Copy `nuts-board-1.0.6.bin` to `SD Card/apps_data/nuts/nuts.bin`.
2. Seat the Nuts board (blank or previously flashed) onto the Flipper GPIO header.
3. Open **Nuts → Settings → Flash Board**, pick the `.bin` file, and confirm. The Flipper drives `BOOT0` (pin 6) and `NRST` (pin 7) automatically and flashes the CH32V307 over UART via WCH-ISP.

### Option 2 — USB-C bootloader (`wchisp` / WCHISPTool)

Hold **BOOT0 high** (Flipper header pin 6 to `3V3` on J3) while plugging USB-C into a computer, then flash with `wchisp flash nuts-board-1.0.6.bin` or WCHISPTool. Remove the BOOT0 jumper and power-cycle.

### Option 3 — WCH-LinkE SWD debugger (J3)

Connect a **WCH-LinkE** to J3 bottom pads (`GND`, `SWDIO`, `SWCLK`; leave `3V3` disconnected while USB-C or Flipper powers the board) and run `wlink flash nuts-board-1.0.6.hex` or WCH-LinkUtility (chip series CH32V30x, RISC-V mode).

On boot, the 5 RGB LEDs play the boot animation (default: Scanner) and settle into live status mode (D1 controller, D2 job, D3 RGMII, D4 SFP/SerDes, D5 link speed).

Then run bring-up: [docs/HARDWARE.md](../docs/HARDWARE.md#7-bring-up). Over USB-C, open the virtual serial port in a terminal and press Enter for the `nuts>` prompt, or type `tui` for the full-screen interactive menu.

## SHA-256

```
ffd5f305d0002feb54014c50e24087b547178d4dc6b85c0a3b121828a83b658f  nuts-board-1.0.6.hex
6721e1e180dec6457032722e22cf3877cd9680b5eca971e5415fb23c197efdca  nuts-board-1.0.6.bin
bb5983a2890150a26c52243c107e97aa02c0945fa5f90f8260f47c2201ffeb04  nuts-1.0.6.fap
```
