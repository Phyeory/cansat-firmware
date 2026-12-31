#!/usr/bin/env bash
# Non-Nix build: uses arm-none-eabi-gcc and make from PATH.
#
#   ./build_firmware.sh          -> firmware/build/cansat.bin + .hex + .elf
#   ./build_firmware.sh clean    -> remove firmware/build
#   ./build_firmware.sh dfu      -> build, then flash over USB DFU (BOOT0 high)
#
# Install the toolchain with ./setup_toolchain.sh --install if needed.
# For a Nix build use ./build_firmware_nix.sh instead.
set -euo pipefail
cd "$(dirname "$0")"

if ! command -v arm-none-eabi-gcc >/dev/null 2>&1 || ! command -v make >/dev/null 2>&1; then
  echo "error: need arm-none-eabi-gcc and make on PATH." >&2
  echo "Install them with: ./setup_toolchain.sh --install" >&2
  echo "or check what is missing with: ./setup_toolchain.sh --check" >&2
  echo "On Nix, use ./build_firmware_nix.sh instead." >&2
  exit 1
fi

if [ "$#" -eq 0 ]; then
  make -C firmware all
else
  make -C firmware "$@"
fi