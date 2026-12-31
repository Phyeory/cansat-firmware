#!/usr/bin/env bash
set -u

# Pure-Nix entry point: outside the flake shell, re-exec inside
# `nix develop` (the combined shell in flake.nix) so make/gcc/python/arm
# all come from the sandboxed Nix store, never from a pip venv.
if [ -z "${CANSAT_IN_NIX:-}" ] && command -v nix >/dev/null 2>&1; then
  cd "$(dirname "$0")"
  exec nix develop .#default --command bash ./run_tests.sh "$@"
fi

cd "$(dirname "$0")"
status=0

echo "== STM32 host unit tests =="
# The C suite runs three times: without the Bosch BSEC library (heater profile
# only) and with it in the air-quality and gas-scan configurations.
if command -v make >/dev/null 2>&1 && command -v "${CC:-gcc}" >/dev/null 2>&1; then
  make -C tests clean test-all || status=1
else
  nix-shell -p gcc gnumake --run 'make -C tests clean test-all' || status=1  # legacy fallback only
fi

echo "== Analysis Python tests =="
if python3 -c 'import numpy, pandas, pytest, matplotlib' >/dev/null 2>&1; then
  python3 -m pytest -q tests || status=1
else
  nix-shell -p 'python3.withPackages (ps: with ps; [ pandas numpy pytest matplotlib ])' \
    --run 'python3 -m pytest -q tests' || status=1  # legacy fallback only
fi

echo "== ARM firmware syntax check =="
ARM_CC="${ARM_CC:-}"
if [ -z "$ARM_CC" ]; then
  if command -v arm-none-eabi-gcc >/dev/null 2>&1; then
    ARM_CC="$(command -v arm-none-eabi-gcc)"
  elif [ -x "$HOME/.nix-profile/bin/arm-none-eabi-gcc" ]; then
    ARM_CC="$HOME/.nix-profile/bin/arm-none-eabi-gcc"
  fi
fi
if [ -n "$ARM_CC" ]; then
  FW_SRCS=(
    firmware/Core/Src/main.c
    firmware/App/Common/src/cansat_frame.c
    firmware/App/Common/src/cansat_hardware_checks.c
    firmware/App/FlightStateMachine/src/cansat_app.c
    firmware/App/FlightStateMachine/src/cansat_actuator.c
    firmware/App/FlightStateMachine/src/cansat_state.c
    firmware/App/Telemetry/src/cansat_csv_log.c
    firmware/App/Telemetry/src/cansat_event_log.c
    firmware/App/Telemetry/src/cansat_event_queue.c
    firmware/App/Telemetry/src/cansat_init_failure.c
    firmware/App/Telemetry/src/cansat_protocol.c
    firmware/App/Telemetry/src/cansat_telemetry_format.c
    firmware/App/Telemetry/src/cansat_tx_queue.c
    firmware/Drivers/CanSat/src/bme688.c
    firmware/Drivers/CanSat/src/cansat_devices.c
    firmware/Drivers/CanSat/src/cansat_gas.c
    firmware/Drivers/CanSat/src/cansat_ground_cal.c
    firmware/Drivers/CanSat/src/cansat_link.c
    firmware/Drivers/CanSat/src/max_m10s.c
    firmware/Drivers/CanSat/src/radio.c
    firmware/Drivers/CanSat/src/sdcard.c
    firmware/Drivers/CanSat/src/servo.c
    firmware/Drivers/CanSat/src/usb_serial.c
  )
  "$ARM_CC" -std=c11 -DSTM32G491xx -DUSE_HAL_DRIVER -fsyntax-only \
    -Ifirmware/Core/Inc \
    -Ifirmware/Drivers/STM32G4xx_HAL_Driver/Inc \
    -Ifirmware/Drivers/STM32G4xx_HAL_Driver/Inc/Legacy \
    -Ifirmware/Drivers/CMSIS/Device/ST/STM32G4xx/Include \
    -Ifirmware/Drivers/CMSIS/Include \
    -Ifirmware/App/Common/inc \
    -Ifirmware/App/FlightStateMachine/inc \
    -Ifirmware/App/Telemetry/inc \
    -Ifirmware/Drivers/CanSat/inc \
    -Ifirmware/Drivers/CanSat/third_party/bme68x \
    "${FW_SRCS[@]}" || status=1
else
  echo "arm-none-eabi-gcc not found; skipped syntax check"
fi

exit "$status"
