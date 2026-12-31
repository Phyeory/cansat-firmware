# Hardware checks

`firmware/App/Common/inc/cansat_hardware_checks.h` provides on-target checks
that can be called from a bench/maintenance build after `cansat_app_init()`
(or after initializing `cansat_devices_t`) and before flight. The aggregate
entry point is:

```c
cansat_hardware_check_t result;
int overall = cansat_hardware_checks_run(&devices, &result);
```

Run these checks on the bench with the parachute/fin mechanism clear and the
GNSS antenna in sky view. `overall == 0` means every check passed; individual
fields in `result` identify failures.

The same aggregate checks are also exposed over the link: the ground-station
`DEBUG` command runs `cansat_hardware_checks_run()` and returns one
`[OK]`/`[FAIL]` per device in a `DEBUG` result packet (see
[GROUND-STATION.md](GROUND-STATION.md)).

| Check | What it verifies |
|---|---|
| `cansat_check_bmp581` | Sensor returns a reading with pressure in 100–1200 hPa and temperature in −60–100 °C. |
| `cansat_check_bme688` | Forced-mode conversion starts, returns a sample within ~200 ms, and temp/pressure/RH/gas resistance are plausible. |
| `cansat_check_lsm6dsv` | Accelerometer/gyroscope axes return finite readings inside sensor limits. |
| `cansat_check_mlx90395` | Magnetometer returns a ready sample with X/Y/Z within ±5000 µT. |
| `cansat_check_sht45` | Triggered conversion returns temperature in −60–125 °C and RH in 0–100 %. |
| `cansat_check_gnss` | Receiver has a fix whose last NMEA update is no older than `MAX_M10S_FIX_TIMEOUT_MS` (2000 ms); stale fixes fail. |
| `cansat_check_sd_readback` | Writes a deterministic 512-byte pattern to reserved LBA 1024, reads it back with `sdcard_read_block()`, and compares every byte. |
| `cansat_check_radio` | Frequency is 434 MHz and SX127x register readback matches the documented link: 250 kHz BW, SF7, 4/5 CR, CRC on, sync word 0x12, 10 dBm, preamble 8, standby mode. |
| `cansat_check_servo_travel` | Enables the PWM output, commands 0°, half-travel and full-travel, and confirms the timer compare pulses reach min/mid/max before disabling the output. |

For the radio compatibility check the ground station must use the same
default settings documented in [SENSORS.md](SENSORS.md):
434.0 MHz, 250 kHz bandwidth, SF7, 4/5 coding rate, CRC enabled, sync word
`0x12`, 10 dBm. The register values are defined once in `radio.h`
(`RADIO_MODEM_CONFIG_1_VALUE = 0x82`, `RADIO_MODEM_CONFIG_2_VALUE = 0x74`,
`RADIO_MODEM_CONFIG_3_VALUE = 0x04`). Runtime changes via the `SET_RADIO`
command follow the same validation; see [GROUND-STATION.md](GROUND-STATION.md).

The host test suite (`tests/`) exercises the same check functions
with fake devices, including failure paths, without requiring hardware.
