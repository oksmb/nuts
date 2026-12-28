# Nuts — Build and flash

You only need to build if you want to change something. Ready-built firmware for the board and the Flipper app is in [`release/`](../release/), and [release/README.md](../release/README.md) has the exact file names and checksums.

## Flash the board

### From the Flipper Zero

No programmer or cable is needed, and it works on a blank board.

1. Copy the `.bin` file from `release/` to `SD Card/apps_data/nuts/` (qFlipper or an SD card reader).
2. Plug the board onto the Flipper.
3. Open **Nuts → Settings → Flash Board**, pick the file and confirm. The Flipper puts the chip into its boot loader by itself.

### Over USB-C

You need [`wchisp`](https://github.com/ch32-rs/wchisp) or WCHISPTool, and a short jumper wire.

1. With the board unpowered, connect header pin 6 (`BOOT0`) to the `3V3` test pad on J3.
2. Plug the board's USB-C port into the computer.
3. Check that the chip answers:

   ```bash
   wchisp info
   ```

4. Flash it, with the name of the file you have:

   ```bash
   wchisp flash release/nuts-board-<version>.bin
   ```

5. Remove the jumper, then unplug the board and plug it back in.

The jumper is needed every time. The `bootloader` command on the board's console is meant to replace it, but does not work: the board restarts into its normal firmware.

### With a WCH-LinkE

Not tested on this board. Connect the programmer to the J3 pads on the bottom (`GND`, `SWDIO`, `SWCLK`), leave `3V3` unconnected while the board has power from USB-C or the Flipper, then:

```bash
wlink flash release/nuts-board-<version>.hex
```

## Install the Flipper app

Copy the `.fap` file from `release/` to `SD Card/apps/GPIO/` and open **Apps → GPIO → Nuts**. It is built for the official firmware, API 88.2.

## Build

### Flipper app

```bash
pip install ufbt
cd nuts && ufbt
```

The app ends up in `nuts/dist/nuts.fap`. With the Flipper on USB, `ufbt launch` installs and starts it.

### Board firmware (CH32V307)

This needs a bare-metal RISC-V GCC with picolibc and WCH's peripheral library. On Debian or Ubuntu:

```bash
sudo apt install gcc-riscv64-unknown-elf picolibc-riscv64-unknown-elf
```

```bash
git clone --depth 1 https://github.com/openwch/ch32v307 ~/ch32v307
```

```bash
make -C fw/ch32v307 SDK=~/ch32v307
```

The firmware ends up in `fw/ch32v307/build/nuts.bin`.

### Release files

`tools/make_release.sh` builds both, and puts them in `release/` with a new README and checksums. In a git checkout, commit changes to `fw/`, `instrument/` and `nuts/` first; the file names then also carry the commit they were built from.

## Test without hardware

The tests run the board's code against a simulated board and network. They need a C compiler and Python 3.

```bash
make -C tests -j8
```

To try the terminal menus on the simulated board (`Ctrl-D` exits):

```bash
make -C tests build/sim_board && stty raw -echo; tests/build/sim_board; stty sane
```

## Use it over USB-C

Without a Flipper, the board is a USB serial port (`/dev/ttyACM0`, `/dev/cu.usbmodem*` or `COMx`).

- **Menus:** open the port in any terminal program (`picocom`, `screen`, PuTTY) and they appear. `q` on the first screen leaves them for the `nuts>` command line.
- **Command line:** type `help` at `nuts>` for the commands, or `tui` to go back to the menus.
- **From a script:** `tools/nuts_cli.py` can print JSON, and its exit code says pass or fail:

  ```bash
  python3 tools/nuts_cli.py --port /dev/ttyACM0 tdr --json
  ```

Two things to watch:

- **Do not plug nuts into a passive PoE port** (24 or 48 V always on). Copper SFP modules are not made for it.
- **Use one USB cable at a time.** With the board and the Flipper under it both on USB, a 10G module can pull the board's 3.3 V down as it starts ([HARDWARE.md](HARDWARE.md#3-power)).
