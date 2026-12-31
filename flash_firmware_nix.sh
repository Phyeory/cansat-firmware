#!/usr/bin/env bash
# Nix flash: uses dfu-util from nixpkgs inside `nix shell`.
#
# The STM32G491 ROM bootloader only enters DFU mode when BOOT0 is high at
# reset: set BOOT0=1, press reset, connect USB, then run this script.
# After flashing, set BOOT0=0 and reset to start the firmware.
set -euo pipefail
cd "$(dirname "$0")"

BIN="${CANSAT_BIN:-firmware/build/cansat.bin}"
if [ ! -f "$BIN" ]; then
  echo "error: $BIN not found; run ./build_firmware_nix.sh first" >&2
  exit 1
fi
if ! command -v nix >/dev/null 2>&1; then
  echo "error: nix not found." >&2
  echo "For a non-Nix flash use ./flash_firmware.sh with dfu-util on PATH." >&2
  exit 1
fi

exec nix shell nixpkgs#dfu-util --command bash ./flash_firmware.sh