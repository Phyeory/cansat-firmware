#!/usr/bin/env bash
# Nix build: runs make inside the repo's Nix firmware shell, which provides
# arm-none-eabi-gcc and make. Safe to run from outside a nix develop shell.
#
#   ./build_firmware_nix.sh          -> firmware/build/cansat.bin + .hex + .elf
#   ./build_firmware_nix.sh clean    -> remove firmware/build
#   ./build_firmware_nix.sh dfu      -> build, then flash over USB DFU (BOOT0 high)
set -euo pipefail
cd "$(dirname "$0")"

if ! command -v nix >/dev/null 2>&1; then
  echo "error: nix not found." >&2
  echo "For a non-Nix build use ./build_firmware.sh after ./setup_toolchain.sh --install." >&2
  exit 1
fi

if [ "$#" -eq 0 ]; then
  exec nix develop .#firmware --command make -C firmware all
fi
exec nix develop .#firmware --command make -C firmware "$@"