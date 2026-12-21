# Offline analysis

This folder reads saved sensor records. The current STM32 project is a
CubeMX peripheral template and does **not** read sensors, log SD data, or
transmit telemetry. The analysis schema follows configured hardware, not
verified firmware output. See [the architecture](ARCHITECTURE.md) and [the
pipeline contract](../docs/DATA-PIPELINE.md).

Only configured hardware fields are accepted: BMP581/BME688 environmental
measurements, LSM6DSV accelerometer/gyroscope, and GNSS. The loader calculates
relative altitude from measured pressure (or GNSS altitude when pressure is
absent). Unknown columns are ignored. CSV and JSON-lines use the same
canonical field names, including `t_ms`; there are no assumed packet aliases.
Missing measurements omit dependent calculations; no values are synthesized
for absent sensors. The BME688 gas element is treated as a resistance-response
sensor, not a species-specific VOC detector. Optional `co2_ppm`/`voc_ppb`
measurements are preserved only when a configured calibrated sensor provides
them; optional `bsec_*` fields are clearly algorithm-derived equivalents.

| Module | Inputs → outputs |
|---|---|
| `cansat_data.py` | canonical CSV/JSON input → configured measured channels, relative altitude, velocity |
| `atmosphere_estimator.py` | measured pressure/temperature/RH → density, lapse rate, dew point, absolute humidity |
| `chemical_estimator.py` | BME688 gas resistance → conductance/log/relative-response features; pressure/temp/RH → moist-air properties; preserve optional measured CO₂/VOC or BSEC estimates |
| `profile_estimator.py` | measured channels + calculated altitude → altitude-bin means and optional GNSS/baro difference |
| `derived_estimator.py` | three measured gyro axes → spectral peak frequency/amplitude |
| `kalman.py` | pressure altitude + IMU/GNSS inputs → explicitly model-based estimates; yaw is relative without a magnetometer |
| `plot_flight.py` | available measured channels and calculations with inputs → PNG plots |
| `test_kalman.py` | algorithm tests against synthetic data; not firmware integration validation |

Examples:

```bash
python3 analysis/atmosphere_estimator.py SD_LOG.csv --csv out/
python3 analysis/chemical_estimator.py SD_LOG.csv --csv out/
python3 analysis/profile_estimator.py SD_LOG.csv --phase descent --dh
python3 analysis/derived_estimator.py SD_LOG.csv --csv out/
python3 analysis/kalman.py altitude SD_LOG.csv --csv out/
python3 analysis/kalman.py attitude SD_LOG.csv --csv out/
python3 analysis/kalman.py trajectory SD_LOG.csv --csv out/
python3 analysis/plot_flight.py SD_LOG.csv --out plots/
```

Install packages with `python3 -m pip install -r requirements.txt` and run the
synthetic algorithm tests with `python3 -m pytest analysis/test_kalman.py -q`.
