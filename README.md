# Atratus Aerospace CanSat — firmware, ground station and offline data processing

Flight and ground software for the Brighton College **Atratus Aerospace** CanSat
(UK CanSat 2026-27), plus post-flight analysis of recorded sensor logs.

**Firmware:** the STM32G491CCT6 custom PCB project lives under `firmware/`:
CubeMX configuration (`CansatMX.ioc`), HAL/CMSIS drivers, and project code
under `firmware/App/` and `firmware/Drivers/CanSat/` — sensor drivers
(BMP581, BME688, LSM6DSV, MLX90395, SHT45, MAX-M10S), flight state machine
and actuator control, SD logging, the binary telemetry/command protocol,
shared radio/USB link abstraction and SX127x LoRa plus USB CDC serial drivers
with UK 433 MHz validation. Host tests run with
`./run_tests.sh`; architecture notes are in
[`docs/FIRMWARE-ARCHITECTURE.md`](docs/FIRMWARE-ARCHITECTURE.md). All
`nCS`/`nRST` pins are active-LOW (idle `GPIO_PIN_SET`, pull-up; SD
chip-select is PB6). Regenerate the CubeMX template from `firmware/` with
STM32CubeMX 6.18.1 (`config load CansatMX.ioc` → `project generate`,
restoring the full HAL/CMSIS packs we pruned) and preserve `USER CODE`
sections.

**Ground station:** `ground_station/` is a Python receiver/decoder and
full-screen terminal UI for live flights and remote control; see
[Ground station](#ground-station-ground_station) below.

**Offline pipeline:** [`analysis/`](analysis/) processes recorded logs after
recovery.

## Build and flash firmware (GCC)

The firmware can be built without IAR using the free `arm-none-eabi-gcc`
toolchain. There are two separate script sets:

**Non-Nix** (uses `arm-none-eabi-gcc`, `make` and `dfu-util` from `PATH`):

```bash
./setup_toolchain.sh --check    # show what is installed/missing
./setup_toolchain.sh --print    # print install command for this OS
./setup_toolchain.sh --install  # install the toolchain
./build_firmware.sh             # -> firmware/build/cansat.bin, .hex, .elf
./build_firmware.sh clean       # remove firmware/build
./flash_firmware.sh             # flash cansat.bin over USB DFU
```

`setup_toolchain.sh` detects Debian/Ubuntu, Fedora/RHEL, Arch, openSUSE,
Alpine and macOS/Homebrew; for other systems it prints the Arm GNU Toolchain
download link.

**Nix** (uses `nix develop .#firmware` and `nix shell nixpkgs#dfu-util`):

```bash
./build_firmware_nix.sh         # -> firmware/build/cansat.bin, .hex, .elf
./build_firmware_nix.sh clean   # remove firmware/build
./flash_firmware_nix.sh         # flash cansat.bin over USB DFU
```

The build uses `firmware/Makefile`, the GNU startup file
`firmware/startup_stm32g491xx_gcc.s`, the linker script
`firmware/stm32g491xx_flash.ld` and minimal newlib stubs in
`firmware/syscalls.c`. It links the application at `0x08000000` (the same
layout as the IAR project) and currently uses about 71 KB of flash and
16 KB of RAM. Inside a Nix shell you can also run `make -C firmware` directly.

To flash over USB: set `BOOT0` high, press reset, connect the USB cable, then
run `./flash_firmware.sh` or `./flash_firmware_nix.sh` (`dfu-util -a 0 -s
0x08000000:leave -D firmware/build/cansat.bin`). Set `BOOT0` back low and
reset to run the firmware. The Bosch BSEC library is optional and not part of
the default GCC build; without it the gas pipeline falls back to Bosch's
heater profile, the same as the IAR project.

## What was removed (online code)

Deleted from this repository (recoverable from git history):

- `src/` — the STM32 firmware: flight loop (`main.c`), peripheral/clock
  init (`board.c`), pin map (`config.h`), interrupt handlers, and every
  sensor/actuator driver: BMP581 barometer, LSM6DSV IMU, MLX90395
  magnetometer, LTR390 UV, TSL2591 light, SCD30 CO₂, SHT45 humidity,
  SAM-M8Q GPS (incl. its UART ISR), ADC reads
  (battery), I²C/SPI bus helpers, spoiler **servos**, E22 radio,
  onboard SD logging and onboard telemetry formatting.
- `inc/stm32g4xx_hal_conf.h`, `stm32g474.ioc` (CubeMX board config) and
  `platformio.ini` (firmware + host-test builds).
- `test/` — host unit tests and the stub-HAL / fake-device harness used
  only to test the deleted firmware drivers.
- `sim/` — the host flight simulator that ran the firmware superloop
  against fake sensors, and its round-trip check.
- `ground-station/station.py` — the old E22 JSON ground station (replaced by
  the LoRa `ground_station/` package described below).
- `TESTING.md` / `WIRING.md` — instructions for the deleted firmware
  build/test harness and flight-hardware wiring.

The deleted G474 firmware cannot initialise, sample, actuate, log from,
or transmit from the CanSat. The CubeMX G491 template above initialises
peripherals only. The analysis schema follows configured hardware only:
BMP581/BME688, LSM6DSV and GNSS inputs. No log format is implemented yet;
the loader accepts canonical CSV columns or the documented compact JSON
keys and ignores unknown columns. A log is not firmware-verified until a
real logger/packet format is implemented and captured.

## Offline pipeline (`analysis/`)

Every estimator takes a `CanSatData` (SD log, ground CSV or JSONL — see
`cansat_data.py`) and returns a pandas DataFrame; every one is also a CLI.
numpy/pandas only, no scipy. System diagram and design decisions:
[`analysis/ARCHITECTURE.md`](analysis/ARCHITECTURE.md).

| Script | What it computes |
|---|---|
| `cansat_data.py` | configured-channel CSV/JSON loader; pressure/GNSS-relative altitude and smoothed finite-difference velocity |
| `kalman.py` | optional sensor-backed altitude, tilt/relative-attitude and trajectory estimates (no event or deployment classifier) |
| `atmosphere_estimator.py` | calculate air density, lapse rate, dew point and absolute humidity when inputs exist |
| `chemical_estimator.py` | BME688 resistance-response features and moist-air properties; optional measured CO₂/VOC and BSEC estimates |
| `profile_estimator.py` | altitude-binned configured sensor measurements; GNSS minus pressure-derived altitude |
| `derived_estimator.py` | gyro-spectrum peak from measured LSM6DSV angular rates |
| `plot_flight.py` | plots only available measured channels and calculations with complete inputs |
| `../tests/test_kalman.py` | algorithm tests against synthetic data; not firmware integration validation |

Typical use:

```bash
python3 -m pip install -r requirements.txt   # one-time
python3 analysis/kalman.py altitude SD_LOG.csv --csv out/   # h, v (+ attitude first)
python3 analysis/kalman.py attitude SD_LOG.csv --csv out/
python3 analysis/kalman.py trajectory SD_LOG.csv --csv out/
python3 analysis/plot_flight.py SD_LOG.csv --out plots/
python3 analysis/atmosphere_estimator.py SD_LOG.csv --csv out/
python3 analysis/chemical_estimator.py SD_LOG.csv --csv out/
python3 analysis/profile_estimator.py SD_LOG.csv --phase descent --dh
python3 analysis/derived_estimator.py SD_LOG.csv --csv out/
python3 -m pytest tests/test_kalman.py -q   # offline accuracy suite
```

## Ground station (`ground_station/`)

`ground_station` implements the binary protocol from
`firmware/App/Telemetry/src/cansat_protocol.c`, receives telemetry, tracks
flight state and packet loss, records CSV, and provides remote control
(arm/disarm, parachute, fins, radio settings) with UK 433 MHz validation. It
is a full-screen terminal UI built on the Python standard library
(`curses`, with Unicode box drawing and braille charts plus an ASCII
fallback); `pyserial` is needed only for a real serial receiver.

```bash
# Simulated flight (no hardware needed)
python3 -m ground_station --sim

# Serial LoRa receiver (explicit port, or auto-detects the first port)
python3 -m ground_station /dev/ttyUSB0
python3 -m ground_station

python3 -m ground_station --list-ports
```

The TUI has five tabs: **Flight** (state, flags, readouts, remote control,
altitude/acceleration charts), **Charts**, **Map** (GNSS track), **Radio**
(editable settings with live airtime/duty/UK checks) and **Logs**. Press `?`
inside the TUI for all keys. Telemetry is saved to `flight_<timestamp>.csv`
on exit; `e` exports immediately. Serial framing is auto-detected, and the
packet format, radio limits, framing and TUI keys are documented in
[`docs/GROUND-STATION.md`](docs/GROUND-STATION.md).

## Repository layout

```
firmware/            STM32G491 firmware (CubeMX project — see firmware/CansatMX.ioc)
  CansatMX.ioc       canonical pin/peripheral config
  Core/              CubeMX-generated template (no drivers yet)
  Drivers/           HAL + CMSIS, pruned to enabled modules/G491 (regenerate for full packs)
  EWARM/             IAR EWARM project files generated by CubeMX
analysis/            offline post-flight pipeline (loader, calculations, optional estimates)
ground_station/      host ground station (binary codec, simulator/serial receiver, CLI, curses TUI)
tests/               host firmware tests and offline Python test suites (incl. test_ground_station.py)
run_tests.sh         runs every host check (C unit tests, pytest, ARM syntax)
docs/                architecture, sensor/storage/hardware notes and GROUND-STATION.md protocol/TUI reference
docs/reports/        PDR publication and budget (LaTeX sources + PDFs)
```

## Licence

MIT, see [LICENSE](LICENSE).
