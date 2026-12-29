# Ground station

`ground_station/` is the host-side receiver, decoder, dashboard and remote
control application for the Celestium CanSat. It needs only the Python 3
standard library; `pyserial` is required only when using a serial LoRa
receiver. The package mirrors the firmware protocol in
`firmware/App/Telemetry/{inc,src}/cansat_protocol.{h,c}` and the radio rules
in `firmware/Drivers/CanSat/{inc,src}/radio.{h,c}`.

## Quick start

```bash
# Demo with a deterministic simulated flight and a local dashboard
python3 -m ground_station --open

# Real serial-attached LoRa receiver (raw binary or newline-delimited hex)
python3 -m ground_station --receiver serial --serial /dev/ttyUSB0 --baud 115200

# Serial receiver that prints/passes newline-delimited hex frames ("RX: ...")
python3 -m ground_station --receiver serial --serial /dev/ttyUSB0 --serial-hex

# Other options
python3 -m ground_station --list-ports
python3 -m ground_station --host 0.0.0.0 --port 8080 --csv flight.csv
python3 -m ground_station --no-csv --no-handshake --command-timeout 2.0
```

The server prints its URL (default `http://127.0.0.1:8080/`) and radio
summary. Telemetry is recorded to a CSV file by default
(`flight_<timestamp>.csv`) and written on shutdown; the same rows are
available live from `/api/export.csv`. `--open` opens the dashboard in the
default browser.

## Receivers and stream framing

`--receiver simulated` uses `CanSatSimulator`: a deterministic INIT → ASCENT
→ DESCENT → LANDING flight with the HP-354 heater profile, optional packet
loss (`loss_every`), and firmware-compatible command/ACK semantics. It can
also be driven manually with `SimulatedTransport` in tests.

`--receiver serial` reads through `SerialTransport` (auto-reconnects every
2 s). `StreamDecoder` accepts a mix of:

- raw binary protocol packets (`43 53 ...`, validated by CRC, with resync on
  corruption);
- newline-terminated hex packets, optionally prefixed with `RX:`, `PKT:`,
  `PACKET:` or `DATA:` (spaces, `:` and `-` separators are ignored);
- newline-terminated JSON telemetry event objects;
- `#` comment lines; `rssi=-91 snr=7.5` values in a comment are attached to
  the next decoded payload as link metadata.

Non-packet text lines are ignored. Oversized line noise is dropped and
counted.

## Binary protocol (version 1)

All integers are little-endian. A packet is:

```text
magic "CS" (2) | version 1 (1) | type (1) | seq u32 (4) | payload_len u8 (1)
| payload (payload_len) | crc16 (2)
```

CRC is CRC-16/CCITT-FALSE (`0x1021`, init `0xFFFF`) over the 9-byte header and
payload (`crc16("123456789") = 0x29B1`). Maximum packet size is 255 bytes.
Message types: `TELEMETRY=1`, `COMMAND=2`, `ACK=3`.

| Packet | Payload length | Total length |
|---|---:|---:|
| Telemetry | 69 | 80 |
| ACK | 20 | 31 |
| Command `PING`/`DEPLOY_PARACHUTE`/`DEPLOY_FINS` | 1 | 12 |
| Command `SET_ARMED` | 2 | 13 |
| Command `SET_RADIO` | 13 | 24 |

### Telemetry payload (69 bytes)

`seq` is the header sequence number; the payload fields are:

| Offset | Field | Type | Scale / units |
|---:|---|---|---|
| 0 | `t_ms` | u32 | ms |
| 4 | `state` | u8 | 0 INIT, 1 ASCENT, 2 DESCENT, 3 LANDING |
| 5 | `flags` | u8 | bit0 armed, bit1 parachute deployed, bit2 fins deployed, bit3 gas valid |
| 6 | `valid_mask` | u8 | bit0 BMP581, bit1 BME688, bit2 LSM6DSV, bit3 MLX90395, bit4 SHT45, bit5 GNSS, bit6 BSEC |
| 7 | `temp_c` | i16 | ÷100 °C (BMP581) |
| 9 | `pressure_hpa` | u32 | ÷100 hPa (BMP581) |
| 13 | `bme_temp_c` | i16 | ÷100 °C |
| 15 | `bme_pressure_hpa` | u32 | ÷100 hPa |
| 19 | `rh_pct` | u16 | ÷100 %RH |
| 21 | `gas_resistance_ohm` | u32 | Ω |
| 25 | `sht_temp_c` | i16 | ÷100 °C |
| 27 | `sht_rh_pct` | u16 | ÷100 %RH |
| 29–33 | `acc_x/y/z` | i16 ×3 | ÷100 m/s² |
| 35–39 | `gyr_x/y/z` | i16 ×3 | ÷10 °/s |
| 41 | `lat_deg` | i32 | ÷1e7 ° |
| 45 | `lon_deg` | i32 | ÷1e7 ° |
| 49 | `gps_alt_m` | i32 | ÷100 m |
| 53 | `sats` | u8 | count |
| 54–62 | `mag_x/y/z` | i32 ×3 | ÷10 µT |
| 66 | `gas_heater_step` | u8 | HP-354 step index |
| 67 | `gas_heater_temp_c` | u16 | °C |

The Python `Telemetry` codec clamps overflow and encodes NaN as zero.

### Commands

Command payloads start with the command ID:
`PING=1`, `SET_ARMED=2`, `DEPLOY_PARACHUTE=3`, `DEPLOY_FINS=4`, `SET_RADIO=5`.

- `PING`, `DEPLOY_PARACHUTE`, `DEPLOY_FINS`: one byte (ID).
- `SET_ARMED`: `ID (1) | armed (u8, 0/1)`.
- `SET_RADIO`: `ID (1) | frequency_hz (u32) | power_dbm (u8) |
  bandwidth_khz (u16) | spreading_factor (u8) | coding_rate_num (u8) |
  coding_rate_den (u8) | sync_word (u8) | crc_on (u8)`.

The ground station validates `SET_RADIO` locally before transmitting
(unsupported hardware settings → `INVALID`, illegal UK settings →
`REJECTED`, no radio frame sent). The CanSat repeats both checks and ACKs the
result; a legal change is applied by the firmware only after the ACK is sent.

### ACK payload (20 bytes)

```text
acked_cmd u8 | result u8 | state u8 | flags u8
| frequency_hz u32 | power_dbm u8 | bandwidth_khz u16
| spreading_factor u8 | coding_rate_num u8 | coding_rate_den u8
| sync_word u8 | crc_on u8 | t_ms u32
```

Result codes: `OK=0`, `FAILED=1`, `INVALID=2`, `UNARMED=3`, `REJECTED=4`.
The ACK reports the CanSat's current state/flags and active radio settings;
`DEPLOY_*` while disarmed returns `UNARMED`.

### Telemetry events

Firmware status events remain JSON lines:
`{"t_ms":...,"type":...,"device":...,"status":...,"detail":...}`.
`type` 1 = `INIT_FAILURE`, 2 = `RUNTIME_FAILURE`; device IDs 1–15 are BME688,
BMP581, LSM6DSV, MLX90395, SHT45, GNSS, SDCARD, RADIO, SERVO1, SERVO2,
ACTUATOR, STATE_MACHINE, GROUND_CAL, CSV_LOG and TELEMETRY.

### Golden vectors

```text
telemetry   435301012a0000004540e2010002083fe907cd8b01008408568a010094118038010048085c129600ceffd5037d00e2ff0000d067b31ed07fecff122f000009c80000009cffffff90010000037c012a5b
ping        43530102640000000101165e
set_armed   43530102650000000202017809
set_radio   43530102c80000000d0560afd6190afa0007040512014ddb
ack         435301036500000014020001018050de190afa0007040512018813000061e1
```

## Radio settings and UK 433 MHz rules

Defaults match `radio.h`: 434.000 MHz, 10 dBm, 250 kHz bandwidth, SF7, CR 4/5,
sync word `0x12`, CRC on. Supported values are bandwidth 125/250/500 kHz, SF
7–12 and coding rates 4/5–4/8; power is 0–17 dBm.

`RadioSettings.uk_errors()` enforces the UK rules used by the dashboard and
`GroundStation.set_radio()`:

- frequency within 433.05–434.79 MHz;
- power ≤ 10 dBm ERP;
- at more than 1 dBm, calculated duty cycle at the 1 s telemetry period must
  be ≤ 10 % (the default link is ≈71.8 ms per 80-byte packet, ≈7.18 % duty);
- at ≤ 1 dBm continuous operation is allowed.

The dashboard shows airtime and duty cycle live for candidate settings and
marks UK legality before sending.

## Station behaviour

- Automatic PING/ACK handshake when the link is quiet; link state is
  `connected` (telemetry within 3.5 s), `handshaking` or `disconnected`.
- Commands get sequence numbers and wait for a matching ACK with a 1.5 s
  timeout by default; a timeout is reported with `timed_out: true`.
- Telemetry sequence gaps are counted as lost packets; duplicates and
  out-of-order packets are tracked separately. Loss percentage is shown in
  status and on shutdown.
- Telemetry history (default 100,000 samples), events (2,000), and command
  history (100) are kept in memory and exportable.
- RSSI/SNR from receiver comment lines are attached to samples and shown in
  status. CSV columns: `t_ms, seq, temp_c, pressure_hpa, bme_temp_c,
  bme_pressure_hpa, rh_pct, gas_resistance_ohm, sht_temp_c, sht_rh_pct,
  acc_x, acc_y, acc_z, gyr_x, gyr_y, gyr_z, lat, lon, gps_alt_m, sats,
  mag_x, mag_y, mag_z, gas_heater_step, gas_heater_temp_c, state, flags,
  valid_mask, rx_time, rx_unix`.

## HTTP API

`StationServer` binds to `127.0.0.1:8080` by default and serves the
self-contained dashboard at `/` (static assets under `/static/`, no CDN).
It is a plain local API; do not expose it to untrusted networks.

| Method | Path | Description |
|---|---|---|
| GET | `/api/status` | Link, handshake, state/flags/valid mask, radio summary, latest sample and counters |
| GET | `/api/telemetry?since=0&limit=5000` | Samples after `since` index: `{"next_index", "samples"}` |
| GET | `/api/events?since=0&limit=500` | Events after `since` index: `{"next_index", "events"}` |
| GET | `/api/radio` | CanSat and receiver settings, defaults and limits |
| GET | `/api/commands?limit=50` | Recent command outcomes: `{"commands": [...]}` |
| GET | `/api/export.csv` | Download all telemetry as CSV |
| POST | `/api/command` | `{"action": "ping"\|"handshake"\|"arm"\|"disarm"\|"deploy_parachute"\|"deploy_fins"}` |
| POST | `/api/radio` | Partial radio update using fields above, e.g. `{"frequency_mhz":433.5,"power_dbm":10}` |
| POST | `/api/handshake` | Force a PING/ACK handshake (`{}`) |

Command and radio POSTs return a `CommandOutcome` JSON object with `ok`,
`seq`, `result`/`result_name`, `ack`, `error`, `local_error`, `timed_out`
and `latency_ms`. HTTP status is `200` on ACKed OK, `422` for local
validation rejection/unsupported settings, `504` on ACK timeout, `502` if no
ACK exists, `400` for malformed requests.

The dashboard displays the state phase track, flags and validity bits,
readouts, altitude/time, temperature/altitude, pressure/time and 3-axis
acceleration charts, a GNSS map with optional OpenStreetMap tiles, event and
command logs, and controls for deploying the parachute/fins, arming and
changing radio settings.

## Tests

```bash
# Ground-station suite (pytest; use the same Python environment as run_tests.sh)
nix-shell -p 'python3.withPackages (ps: with ps; [ pytest ])' \
  --run 'python3 -m pytest -q tests/test_ground_station.py'

# Full repository checks: C host tests, Python suites and ARM syntax check
./run_tests.sh
```

The ground-station tests cover golden protocol vectors, codec/validation,
events, radio/UK duty rules, stream decoding/resync, simulator flight and
command semantics, station link/handshake/timeout/loss/CSV behaviour, and the
HTTP API/dashboard assets.
