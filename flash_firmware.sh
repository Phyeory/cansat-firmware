#!/usr/bin/env bash
# Non-Nix flash: uses dfu-util from PATH.
#
# The STM32G491 ROM bootloader only enters DFU mode when BOOT0 is high at
# reset: set BOOT0=1, press reset, connect USB, then run this script.
# After flashing, set BOOT0=0 and reset to start the firmware.
# For a Nix flash use ./flash_firmware_nix.sh instead.
set -euo pipefail
cd "$(dirname "$0")"

BIN="${CANSAT_BIN:-firmware/build/cansat.bin}"
if [ ! -f "$BIN" ]; then
  echo "error: $BIN not found; run ./build_firmware.sh first" >&2
  exit 1
fi
if ! command -v dfu-util >/dev/null 2>&1; then
  echo "error: dfu-util not found." >&2
  echo "Install it with ./setup_toolchain.sh --install" >&2
  echo "On Nix, use ./flash_firmware_nix.sh instead." >&2
  exit 1
fi

dfu-util -a 0 -s 0x08000000:leave -D "$BIN"