#!/bin/sh
# Builds the Rev C board firmware and Flipper Zero app and writes them to release/
# alongside a README with SHA-256 checksums.
#
#   tools/make_release.sh
#
# Needs WCH's CH32V307 SDK (SDK=..., see fw/ch32v307/Makefile), a RISC-V GCC
# toolchain, and ufbt for the Flipper app. When run inside a git repository with
# a clean tree, filenames include the short commit hash; otherwise they use the
# firmware version alone.
set -eu
cd "$(dirname "$0")/.."

SRC="fw instrument nuts"
ver=$(sed -n 's/^#define NUTS_FW_VERSION "\(.*\)"/\1/p' instrument/inst.h)
rev=""
if git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    if [ -n "$(git status --porcelain -- $SRC)" ]; then
        echo "uncommitted changes in $SRC: commit them first" >&2
        exit 1
    fi
    rev=$(git log -1 --format=%h -- $SRC)
    name="$ver-$rev"
    src_note="Built from commit \`$rev\` by \`tools/make_release.sh\`."
else
    name="$ver"
    src_note="Built by \`tools/make_release.sh\`."
fi
CROSS=${CROSS:-riscv64-unknown-elf-}

make -C fw/ch32v307 clean
make -C fw/ch32v307 -j4
(cd nuts && ufbt)

mkdir -p release
rm -f release/nuts-board-*.hex release/nuts-board-*.bin release/nuts-*.fap
cp fw/ch32v307/build/nuts.bin "release/nuts-board-$name.bin"
"${CROSS}objcopy" -O ihex fw/ch32v307/build/nuts.elf "release/nuts-board-$name.hex"
cp nuts/dist/nuts.fap "release/nuts-$name.fap"

cd release
sums=$(sha256sum "nuts-board-$name.hex" "nuts-board-$name.bin" "nuts-$name.fap")
cat > README.md <<EOF
# Nuts $ver — ready-built firmware for Rev C

$src_note For Rev C boards (CH32V307WCU6 + Motorcomm YT8531SH bridge + 5 RGB LEDs).

| File | What it is |
|---|---|
| \`nuts-board-$name.bin\` | Raw board firmware binary (flash at \`0x08000000\`; also used by the Flipper's built-in flasher). |
| \`nuts-board-$name.hex\` | Same board firmware in Intel HEX format (for \`wlink\` / WCH-LinkUtility / \`wchisp\`). |
| \`nuts-$name.fap\` | Flipper Zero app (stock official firmware, API 88.2). |

## Installing the Flipper app

Copy \`nuts-$name.fap\` to \`SD Card/apps/GPIO/\` (via qFlipper or SD reader) and open **Apps → GPIO → Nuts**.

## Flashing the board

### Option 1 — Straight from the Flipper Zero (no programmer needed)

1. Copy \`nuts-board-$name.bin\` to \`SD Card/apps_data/nuts/nuts.bin\`.
2. Seat the Nuts board (blank or previously flashed) onto the Flipper GPIO header.
3. Open **Nuts → Settings → Flash Board**, pick the \`.bin\` file, and confirm. The Flipper drives \`BOOT0\` (pin 6) and \`NRST\` (pin 7) automatically and flashes the CH32V307 over UART via WCH-ISP.

### Option 2 — USB-C bootloader (\`wchisp\` / WCHISPTool)

Hold **BOOT0 high** (Flipper header pin 6 to \`3V3\` on J3) while plugging USB-C into a computer, then flash with \`wchisp flash nuts-board-$name.bin\` or WCHISPTool. Remove the BOOT0 jumper and power-cycle.

### Option 3 — WCH-LinkE SWD debugger (J3)

Connect a **WCH-LinkE** to J3 bottom pads (\`GND\`, \`SWDIO\`, \`SWCLK\`; leave \`3V3\` disconnected while USB-C or Flipper powers the board) and run \`wlink flash nuts-board-$name.hex\` or WCH-LinkUtility (chip series CH32V30x, RISC-V mode).

On boot, the 5 RGB LEDs play the boot animation (default: Scanner) and settle into live status mode (D1 controller, D2 job, D3 RGMII, D4 SFP/SerDes, D5 link speed).

Then run bring-up: [docs/HARDWARE.md](../docs/HARDWARE.md#7-bring-up). Over USB-C, open the virtual serial port in a terminal and press Enter for the \`nuts>\` prompt, or type \`tui\` for the full-screen interactive menu.

## SHA-256

\`\`\`
$sums
\`\`\`
EOF
echo "release/ updated: $name"
