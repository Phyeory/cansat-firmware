# Sensors

| Sensor | Measures | Units | Interface | Protocol |
|---|---|---|---|---|
| BMP581 | Temperature, pressure | °C, hPa | SPI1 | Register read, 6-byte burst |
| BME688 | Temperature, pressure, humidity, gas resistance | °C, hPa, %RH, Ω | SPI1 | Bosch BME68x API; parallel mode running Bosch's heater profile, or forced mode under BSEC (see below) |
| SHT45 | Temperature, humidity | °C, %RH | I2C1 (0x44) | Command 0xFD, 6-byte read, CRC-8 per word |
| LSM6DSV | Acceleration, angular rate | m/s², °/s | SPI1 | Register read, 12-byte burst |
| MLX90395 | Magnetic field X/Y/Z | µT | SPI1 | Command sequence, 12-byte read |
| MAX-M10S | Latitude, longitude, altitude, satellite count, fix | deg, m, count, bool | USART1 (9600 8N1) | NMEA 0183 (RMC, GGA) |

## Timing

- Sensors sampled every 100 ms (`t_ms` = ms since boot).
- The gas pipeline polls the BME688 every 50 ms, between frame ticks, so no heater step is missed.
- Telemetry frame queued every 1000 ms.

## Gas sampling (BME688)

The BME688's gas reading is the resistance of a heated metal-oxide element.
Heating it to different temperatures and for different times makes it respond
to different gases: a **heater profile** is a list of such steps. Gas sampling
runs during `DESCENT` and `LANDING` and is switched off in `ASCENT` (set
`CANSAT_GAS_ALWAYS_ON` in `cansat_config.h` to run it in every state). It is
logged to the SD card only; the radio packet is unchanged.

`cansat_gas.c` has three configurations, chosen at build time:

| Configuration | What the sensor does | Logged |
|---|---|---|
| No BSEC library (default when it is not installed) | Runs Bosch's standard heater profile HP-354 continuously: 320/100/100/100/200/200/200/320/320/320 °C for 5/2/10/30/5/5/5/5/5/5 repeats of 140 ms (10.8 s per pass) | one reading every 140 ms: temperature, pressure, humidity, gas resistance, heater step and its temperature |
| BSEC air quality (`CANSAT_GAS_BSEC_SOLUTION=1`) | One forced measurement every 3 s: heater 380 °C for 1 s | the reading, plus IAQ, static IAQ, CO2-equivalent, breath-VOC-equivalent, gas percentage, compensated gas resistance and the stabilisation/run-in flags |
| BSEC gas scan (`CANSAT_GAS_BSEC_SOLUTION=2`) | HP-354 for 10.8 s, then 108 s of sleep (Bosch's example model) | the readings, plus four gas-class probabilities |

Notes:

- BSEC is Bosch's closed-source library under a click-through licence and is
  not committed; see `firmware/Drivers/CanSat/third_party/bsec2/README.md`.
- A row carries the BME688 fields only when a heater step completed for it;
  `gas_resistance_ohm` is empty when that step's gas reading was invalid.
- BSEC needs minutes to stabilise: its accuracy is 0 during run-in.
- Bosch's API already returns °C and % with float compensation; the driver
  converts only pressure (Pa to hPa).
- Failures are reported as `CANSAT_DEVICE_BME688` runtime events with status
  `1` (sensor read failed) or `2` (BSEC call failed; the heater profile runs
  instead). Any BSEC failure falls back to the heater profile, so readings
  keep being logged.

## Storage and link

- SD card: SPI3, buffered raw block writes (512 bytes), CSV stream starting at LBA 4096; see [STORAGE.md](STORAGE.md) for the raw-sector layout and readback tool.
- Radio: SX127x LoRa, SPI2, 434.0 MHz, 250 kHz bandwidth, SF7, 4/5 coding rate, CRC on, sync word 0x12, 10 dBm, blocking TX. Register values are defined once in `radio.h` (`MODEM_CONFIG_1=0x82`, `MODEM_CONFIG_2=0x74`, `MODEM_CONFIG_3=0x04`) and checked by `radio_check_config()`. The ground station must use the same default settings; settings can be changed at runtime with the `SET_RADIO` command, which the firmware validates for supported values and UK 433 MHz rules before applying and ACKing.
- USB: STM32 USB full-speed CDC-ACM virtual serial port (PA11/PA12), same protocol bytes as the radio. `cansat_link` sends every packet on both radio and USB when each is available; the ground station connects with `python3 -m ground_station --usb [PORT]`.
