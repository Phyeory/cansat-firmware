# Sensors

| Sensor | Measures | Units | Interface | Protocol |
|---|---|---|---|---|
| BMP581 | Temperature, pressure | °C, hPa | SPI1 | Register read, 6-byte burst |
| BME688 | Temperature, pressure, humidity, gas resistance | °C, hPa, %RH, Ω | SPI1 | Bosch BME68x API, forced mode, 300°C / 100 ms heater |
| SHT45 | Temperature, humidity | °C, %RH | I2C1 (0x44) | Command 0xFD, 6-byte read, CRC-8 per word |
| LSM6DSV | Acceleration, angular rate | m/s², °/s | SPI1 | Register read, 12-byte burst |
| MLX90395 | Magnetic field X/Y/Z | µT | SPI1 | Command sequence, 12-byte read |
| MAX-M10S | Latitude, longitude, altitude, satellite count, fix | deg, m, count, bool | USART1 (9600 8N1) | NMEA 0183 (RMC, GGA) |

## Timing

- Sensors sampled every 100 ms (`t_ms` = ms since boot).
- Telemetry frame queued every 1000 ms.

## Storage and link

- SD card: SPI3, buffered raw block writes (512 bytes), CSV stream starting at LBA 4096; see [STORAGE.md](STORAGE.md) for the raw-sector layout and readback tool.
- Radio: SX127x LoRa, SPI2, 434.0 MHz, 250 kHz bandwidth, SF7, 4/5 coding rate, CRC on, sync word 0x12, 10 dBm, blocking TX. Register values are defined once in `radio.h` (`MODEM_CONFIG_1=0x82`, `MODEM_CONFIG_2=0x74`, `MODEM_CONFIG_3=0x04`) and checked by `radio_check_config()`. The ground station must use the same settings.
