# Offline data pipeline contract

## Firmware status

The STM32G491 firmware now includes sensor drivers, the flight state machine,
buffered raw-sector CSV logging, JSON telemetry serialization, radio/SD/servo
drivers, and host tests under `tests/`. Captured logs still need to be
produced on real hardware and validated; the analysis schema below is the
shared contract used by the firmware serializer and the loader. The raw SD
layout and readback command are documented in
[STORAGE.md](STORAGE.md); hardware validation steps are in
[HARDWARE-CHECKS.md](HARDWARE-CHECKS.md).

## Accepted inputs

The offline loader accepts saved canonical CSV or JSON-lines records (`t_ms`
plus canonical channel names). Unknown input fields are discarded rather than
carried into analysis. Current firmware JSON uses the canonical field names
below; update both the firmware serializer and loader maps if compact aliases
are introduced.

| Hardware/configuration | Canonical fields | Compact JSON keys |
|---|---|---|
| MCU clock / packet metadata | `t_ms`, `seq` | same names |
| BMP581 | `temp_c`, `pressure_hpa` | same names |
| BME688 | `bme_temp_c`, `bme_pressure_hpa`, `rh_pct`, `gas_resistance_ohm` | same names; CSV logs carry them only in the row of a completed heater step, and `gas_resistance_ohm` is empty when that gas reading was invalid |
| BME688 heater scan | `gas_heater_step`, `gas_heater_temp_c` | CSV only; profile step (0-9) and its heater temperature for the row's BME688 fields |
| SHT45 | `sht_temp_c`, `sht_rh_pct` | same names; retained separately from BME688 environmental readings |
| Optional calibrated chemical sensor | `co2_ppm`, `voc_ppb` | same names; include only when firmware records measured concentrations from suitable sensors |
| Bosch BSEC algorithm | `bsec_iaq`, `bsec_iaq_accuracy`, `bsec_static_iaq`, `bsec_co2_equivalent_ppm`, `bsec_bvoc_equivalent_ppm`, `bsec_gas_percentage`, `bsec_comp_gas_ohm`, `bsec_stabilized`, `bsec_run_in`; with the gas-scan solution also `bsec_gas_estimate_1`…`_4`, `bsec_gas_estimate_accuracy` | CSV only, in the row where BSEC produced them; algorithm estimates/equivalents, not direct concentrations. Filled only when the Bosch BSEC library is installed on the firmware; `bsec_gas_estimate_*` are gas-class probabilities from the gas-scan solution |
| LSM6DSV | `acc_x/y/z`, `gyr_x/y/z` | same names |
| GNSS | `lat`, `lon`, `gps_alt_m`, `sats` | same names |

This schema follows configured hardware in `firmware/CansatMX.ioc` and
`firmware/Core/Inc/main.h` and is implemented by
`cansat_telemetry_format.c` for both CSV and compact JSON. Update the firmware
serializer and loader maps together whenever the schema changes. The selected list includes the BME688 gas-resistance sensor but no
dedicated CO₂ sensor. A BME688 resistance response is not a VOC species
concentration or CO₂ measurement; optional BSEC equivalents are algorithm
outputs, while real CO₂ concentration requires a dedicated sensor.

## Outputs

The pipeline emits only input measurements and calculations with explicit
source fields:

- Relative `alt_m`: ISA pressure-altitude calculation using the median of the
  first five seconds as the pad reference. If pressure is absent, GNSS altitude
  is referenced to its first valid sample.
- Vertical velocity: smoothed finite difference of calculated altitude and
  timestamps.
- Air density: measured pressure and temperature.
- Dew point and absolute humidity: measured temperature and RH.
- Lapse rate: altitude-bin means of measured temperature.
- GNSS minus pressure-derived altitude: only samples with valid GPS data.
- Gyroscope spectral peak: FFT of the three measured gyro axes.
- Optional Kalman estimates: clearly model-based outputs requiring the
  corresponding pressure, accelerometer, gyroscope, and GNSS inputs. Absolute
  yaw is not observable without a magnetometer, which is not configured.

Missing source fields omit the dependent calculation. The analysis does not
produce measurements from absent hardware, health-bit expansions, event or
chute labels, wind estimates, retired sensor channels, or an NN training set.

See [the analysis README](../analysis/README.md) for commands and [the
architecture](../analysis/ARCHITECTURE.md) for input/output details. Synthetic
unit tests check algorithm behavior but are not firmware integration tests.
