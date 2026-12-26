# Offline analysis: supported inputs and outputs

The current STM32G491 CubeMX project initializes peripherals but contains no
sensor drivers, sampling loop, SD logger, or telemetry encoder. Therefore this
analysis package accepts saved records but cannot yet claim that any log came
from the current firmware. Hardware names below describe the configured
sensor set, not confirmed acquisition. See the [firmware status](../README.md)
and [pipeline contract](../docs/DATA-PIPELINE.md).

## Input channels

The loader in `cansat_data.py` accepts only the following configured channel
families. CSV and JSON-lines use the same canonical names. Unknown columns
are ignored.

| Source | Accepted measured fields | Notes |
|---|---|---|
| MCU/log metadata | `t_ms`, `seq` | `t_ms` is required; sequence is not treated as a physical measurement |
| BMP581 | `temp_c`, `pressure_hpa` | pressure is the source for calculated relative altitude |
| BME688 | `bme_temp_c`, `bme_pressure_hpa`, `rh_pct`, `gas_resistance_ohm` | gas resistance is a sensor response, not a species-specific VOC concentration; present only in rows holding a completed heater step, and empty when that gas reading was invalid |
| BME688 heater scan | `gas_heater_step`, `gas_heater_temp_c` | which step of the heater profile produced the row's BME688 fields |
| SHT45 | `sht_temp_c`, `sht_rh_pct` | separate temperature/RH measurements; preferred source for humidity-derived outputs when present |
| Optional calibrated chemical sensor | `co2_ppm`, `voc_ppb` | accepted as measurements only when a physical sensor and firmware provide calibrated concentrations |
| Optional BSEC algorithm | `bsec_iaq`, `bsec_iaq_accuracy`, `bsec_static_iaq`, `bsec_co2_equivalent_ppm`, `bsec_bvoc_equivalent_ppm`, `bsec_gas_percentage`, `bsec_comp_gas_ohm`, `bsec_stabilized`, `bsec_run_in`; with the gas-scan solution also `bsec_gas_estimate_1`…`_4`, `bsec_gas_estimate_accuracy` | algorithm estimates/equivalents, not direct species concentrations; present only in rows where the Bosch BSEC library produced them and empty when it is not installed on the firmware |
| LSM6DSV | `acc_x/y/z`, `gyr_x/y/z` | accelerometer and gyroscope measurements |
| GNSS | `lat`, `lon`, `gps_alt_m`, `sats` | receiver outputs / fix metadata |

The field list must be revised with the firmware when actual drivers and
telemetry field names are implemented. The current schema intentionally
ignores columns outside this set. A BME688 resistance response alone cannot
identify a VOC species or measure CO₂; CO₂ requires a dedicated sensor.

## Direct calculations

Only create a calculated quantity if its source samples are present:

| Output | Source | Meaning / limitation |
|---|---|---|
| `alt_m` | pressure + first five seconds as pad reference; otherwise GNSS altitude | ISA pressure-altitude approximation relative to the first valid reference, not a direct sensor output |
| velocity | `alt_m`, `t_ms` | smoothed finite difference |
| air density | pressure + temperature | ideal-gas approximation using dry-air gas constant |
| dew point / absolute humidity | measured temperature + measured RH | Magnus approximation; prefers SHT45 values, then BME688 values |
| lapse rate | calculated altitude + measured temperature | slope of altitude-bin mean temperatures |
| GNSS/baro difference | GNSS altitude + pressure-derived altitude | emitted only for valid GNSS samples |
| gyro spectral peak | all three measured gyro axes + time | dominant frequency/amplitude in the configured FFT band; not a chute/swing event label |
| gas conductance | BME688 gas resistance | reciprocal resistance in µS; sensor-response feature |
| log/relative gas response | BME688 gas resistance | log₁₀ resistance and ratio to the first valid sample; neither is a VOC concentration |
| moist-air properties | pressure + temperature + RH | vapor pressure, mixing ratio, specific humidity, and moist-air density |

## Optional model-based estimates

`kalman.py` contains model-based state estimates, which are kept separate from
measurements and formula-derived values. Altitude filtering requires
pressure-derived altitude and acceleration. Tilt/attitude requires the three
accelerometer and three gyroscope axes. Without a configured magnetometer,
absolute yaw is unobservable and the reported yaw is only a gyro-integrated
relative estimate. The trajectory estimate additionally depends on GNSS and
inertial inputs and carries model assumptions; it is not a direct GNSS product.

The pipeline does not produce discrete flight-event labels or a supervised
model target.

## Processing flow

```mermaid
flowchart LR
    A[Saved CSV or JSONL] --> B[Configured-field loader]
    B --> C[Measured channels]
    B --> D[Pressure/GNSS-relative altitude]
    C --> E[Conditional formula calculations]
    D --> E
    C --> F[Optional model-based filters]
    D --> F
    E --> G[CSV summaries and plots]
    F --> G
```

Run `python3 analysis/plot_flight.py LOG.csv --out plots/` to generate plots
only for available channels. The scripts never infer a missing sensor value.
