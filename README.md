# Celestium CanSat — offline data processing

Post-flight (offline) processing for the Brighton College **Celestium**
CanSat (UK CanSat 2026-27): load a recovered flight log, run the offline
Kalman/RTS filter stack, derive the science products, plot them, and build
the neural-network training set.

**Firmware status:** the old STM32G474 flight code was deleted (see
below), but a fresh **STM32CubeMX-generated template for the
STM32G491CCT6** custom PCB is now back in the repo under `firmware/` —
`firmware/CansatMX.ioc` (canonical pin/peripheral config),
`firmware/Core/` (CubeMX `main.c`/`MX_*_Init`, empty loop) and
`firmware/Drivers/` (HAL + CMSIS, pruned to the enabled modules and
G491 headers only; EWARM project in `firmware/EWARM/`). It initialises
clocks/GPIOs/buses only: **no sensor drivers, flight state machine, SD
logging or radio code exists yet** — that gets written on top of this
template, in `USER CODE` sections / new modules. All `nCS`/`nRST` pins
are active-LOW (idle `GPIO_PIN_SET`, pull-up; SD chip-select is PB6).
Regenerate with STM32CubeMX 6.18.1 from `firmware/`:
`config load CansatMX.ioc` → `project generate` (restores the full
HAL/CMSIS packs we pruned). The rest of the repo is
the offline Python pipeline in [`analysis/`](analysis/), plus the design
and report documents.

## What was removed (online code)

Deleted from this repository (recoverable from git history):

- `src/` — the STM32 firmware: flight loop (`main.c`), peripheral/clock
  init (`board.c`), pin map (`config.h`), interrupt handlers, and every
  sensor/actuator driver: BMP581 barometer, LSM6DSV IMU, MLX90395
  magnetometer, LTR390 UV, TSL2591 light, SCD30 CO₂, SHT45 humidity,
  SAM-M8Q GPS (incl. its UART ISR), BPW34 radiation counter, ADC reads
  (O₃ cell, battery), I²C/SPI bus helpers, spoiler **servos**, E22 radio,
  onboard SD logging and onboard telemetry formatting.
- `inc/stm32g4xx_hal_conf.h`, `stm32g474.ioc` (CubeMX board config) and
  `platformio.ini` (firmware + host-test builds).
- `test/` — host unit tests and the stub-HAL / fake-device harness used
  only to test the deleted firmware drivers.
- `sim/` — the host flight simulator that ran the firmware superloop
  against fake sensors, and its round-trip check.
- `ground-station/station.py` — the live, in-flight E22 ground station.
- `TESTING.md` / `WIRING.md` — instructions for the deleted firmware
  build/test harness and flight-hardware wiring.

The deleted G474 firmware cannot initialise, sample, actuate, log from,
or transmit from the CanSat. The CubeMX G491 template above initialises
peripherals only. The historical log formats are kept as *data schemas*
in `analysis/cansat_data.py` (`PACKET_MAP` / `SD_MAP`), so previously
recorded SD CSVs, ground-station CSVs and JSONL telemetry still parse —
new firmware CSV/JSON output must match those schemas (or update them
in the same commit).

## Offline pipeline (`analysis/`)

Every estimator takes a `CanSatData` (SD log, ground CSV or JSONL — see
`cansat_data.py`) and returns a pandas DataFrame; every one is also a CLI.
numpy/pandas only, no scipy. System diagram and design decisions:
[`analysis/ARCHITECTURE.md`](analysis/ARCHITECTURE.md).

| Script | What it computes |
|---|---|
| `cansat_data.py` | loader: SD CSV / ground CSV / JSONL → canonical columns; `get_vel` = Δh/Δt central difference + median filter |
| `kalman.py` | offline KF stack: linear KF `[h,v,b]` + RTS smoother (altitude/velocity), MEKF (attitude), error-state EKF + RTS (trajectory), flight events — each importable *and* a CLI subcommand |
| `atmosphere_estimator.py` | air density; lapse rate; dew point; absolute humidity |
| `profile_estimator.py` | 50 m-binned science-channel means; radiation count rate; GNSS−baro Δh |
| `ozone_estimator.py` | O3-B4 electrode mV → ppb (needs the bench cal JSON) |
| `derived_estimator.py` | oscillation FFT (dominant freq + amplitude) and horizontal drift per 50 m bin |
| `plot_flight.py` | every channel vs the KF-smoothed altitude (ascent solid / descent dashed) + the two compulsory plots + overview sheet |
| `nn_dataset.py` | uniform 10 Hz grid, z-score, sliding windows, chronological split; hypothesis inputs (altitude, temperature, pressure, humidity, solar radiation) → ozone label → `.npz` + flat CSV + metadata JSON |
| `test_kalman.py` | pytest suite: filter accuracy vs a synthetic noisy flight with known truth |

Typical use:

```bash
python3 -m pip install -r requirements.txt   # one-time
python3 analysis/kalman.py altitude SD_LOG.csv --csv out/   # h, v (+ attitude first)
python3 analysis/kalman.py attitude SD_LOG.csv --csv out/
python3 analysis/kalman.py trajectory SD_LOG.csv --csv out/
python3 analysis/kalman.py events SD_LOG.csv
python3 analysis/plot_flight.py SD_LOG.csv --out plots/
python3 analysis/nn_dataset.py SD_LOG.csv --out nn/
python3 analysis/atmosphere_estimator.py SD_LOG.csv --csv out/
python3 analysis/profile_estimator.py SD_LOG.csv --phase descent --dh
python3 analysis/ozone_estimator.py SD_LOG.csv --sens 0.85 --zero 2.0 --save-cal o3cal.json

python3 -m pytest analysis/test_kalman.py -q   # offline accuracy suite
```

## Repository layout

```
firmware/            STM32G491 firmware (CubeMX project — see firmware/CansatMX.ioc)
  CansatMX.ioc       canonical pin/peripheral config
  Core/              CubeMX-generated template (no drivers yet)
  Drivers/           HAL + CMSIS, pruned to enabled modules/G491 (regenerate for full packs)
  EWARM/             IAR EWARM project files generated by CubeMX
analysis/            offline post-flight pipeline (loader, Kalman/RTS, NN dataset)
docs/                data-pipeline and Kalman-noise design documents
docs/reports/        PDR publication and budget (LaTeX sources + PDFs)
```

## Licence

MIT, see [LICENSE](LICENSE).
