# Ground station

`ground_station/` is the host-side receiver, decoder, terminal UI and remote
control application for the Atratus Aerospace CanSat. It needs only the Python 3
standard library (`curses`); `pyserial` is required only when using a serial
LoRa receiver or the CanSat USB CDC port. The package mirrors the firmware protocol in
`firmware/App/Telemetry/{inc,src}/cansat_protocol.{h,c}` and the radio rules
in `firmware/Drivers/CanSat/{inc,src}/radio.{h,c}`.

## Quick start

```bash
# Simulated flight (no receiver hardware needed)
python3 -m ground_station --sim

# Serial-attached LoRa receiver: explicit port, or auto-detect the first port
python3 -m ground_station /dev/ttyUSB0
python3 -m ground_station

# Wired USB link straight to the CanSat's USB CDC serial port
python3 -m ground_station --usb /dev/ttyACM0
python3 -m ground_station --usb

# Other options
python3 -m ground_station --list-ports
python3 -m ground_station /dev/ttyUSB0 --baud 115200
```

The ground station starts directly in a full-screen terminal UI. It needs an
interactive terminal of at least 92 columns × 28 rows; below that it shows a
resize message. Telemetry is recorded to a CSV file by default
(`flight_<timestamp>.csv`, written on exit); press `e` in the TUI to write it
immediately. Quitting prints the number of packets/events received and the
packet loss percentage.

## Receivers and stream framing

`--sim` uses `CanSatSimulator`: a deterministic INIT → ASCENT → DESCENT →
LANDING flight with the HP-354 heater profile, optional packet loss
(`loss_every`), and firmware-compatible command/ACK semantics. It is also
driven manually with `SimulatedTransport` in tests.

Without `--sim`, one `SerialTransport` class carries the protocol over either
link (`link="radio"` or `link="usb"`). It reads through the serial port and
auto-reconnects every 2 s. If `PORT` is omitted, a matching detected serial
port is used. For a LoRa receiver bridge, framing is auto-detected: outgoing
commands are sent as raw binary until hex-framed input is seen, then as
newline-terminated hex lines (`hex_framing=True`/`False` can still force a
mode programmatically). For `--usb`, the CanSat's USB CDC virtual serial port
carries the same binary protocol packets directly; framing is always raw
binary and the baud rate is ignored.
`StreamDecoder` accepts a mix of:

- raw binary protocol packets (`43 53 ...`, validated by CRC, with resync on
  corruption);
- newline-terminated hex packets, optionally prefixed with `RX:`, `PKT:`,
  `PACKET:` or `DATA:` (spaces, `:` and `-` separators are ignored);
- newline-terminated JSON telemetry event objects;
- `#` comment lines; `rssi=-91 snr=7.5` values in a comment are attached to
  the next decoded payload as link metadata.

Non-packet text lines are ignored. Oversized line noise is dropped and
counted.

## Terminal UI

The UI uses alternate-screen curses, colour (when the terminal supports it),
box-drawn panels, live redrawing, modal dialogs and mouse-clickable tabs.
When UTF-8 is unavailable it falls back to pure ASCII borders and charts.
Charts use braille dots for high resolution on Unicode terminals and `*`
markers in ASCII mode.

A status header always shows link state, handshake result/latency, last-RX
age, packet loss, RSSI/SNR and the CSV filename. Six tabs cover all station
features:

| Tab | Contents |
|---|---|
| `1 Flight` | Phase track (INIT/ASCENT/DESCENT/LANDING), flags (ARMED, PARACHUTE, FINS, GAS VALID), sensor-validity dots, remote-control buttons and command status, all telemetry readouts, altitude vs time (plus acceleration vs time on wide terminals) |
| `2 Charts` | Altitude vs time, temperature vs altitude, pressure vs time and 3-axis acceleration charts |
| `3 Map` | Auto-fitting north-up GNSS track from the latest 5,000 fixes, start/now markers, scale bar, span and distance from start |
| `4 Radio` | Editable radio settings (frequency, power, bandwidth, spreading factor, coding rate, sync word, CRC) with live airtime, duty-cycle, UK-legality badge and error list; current CanSat/receiver settings |
| `5 Logs` | Telemetry event log and command history (newest first, scrolling) |
| `6 Debug` | Results of the hardware ping: one `[OK]`/`[FAIL]` per chip/sensor, SD card, radio and servo |

### Keys

| Key | Action |
|---|---|
| `1`–`6`, `Tab` / `Shift-Tab` | Switch tabs (tabs are also mouse-clickable) |
| `q` | Quit (CSV is saved) |
| `?` / `F1` | Help overlay |
| `e` | Export CSV now |
| `x` | PING / handshake |
| `a` | Arm (confirmation dialog) |
| `d` | Disarm |
| `p` | Deploy parachute (confirmation dialog; requires armed) |
| `f` | Deploy fins (confirmation dialog; requires armed) |
| `r` | Debug tab: run a hardware ping (`Enter`/`Space` also run it) |
| `↑`/`↓` (or `k`/`j`) | Radio tab: select a field or button |
| `←`/`→` (or `h`/`l`) | Radio tab: adjust the selected value |
| `Enter` / `Space` | Radio tab: edit a numeric field, toggle a choice, or activate the selected button |
| `s` / `r` | Radio tab: apply to CanSat / reset form to defaults |
| `PgUp`/`PgDn` (or `[`/`]`) | Logs tab: scroll older/newer |
| `Ctrl-U` | While editing: clear the input; `Enter` confirms, `Esc` cancels |

Radio numeric fields (frequency MHz, power dBm, sync word hex) open an inline
edit prompt; `←`/`→` steps frequency by 10 kHz, power by 1 dBm and sync word
by one. Confirm dialogs use `y`/`Y` to accept and `n`/`N`/`Esc` to cancel.
Arm, parachute and fins actions only fire when the link is connected and the
flags allow them; deploy commands also require the CanSat to be armed.

## Binary protocol (version 1)

All integers are little-endian. A packet is:

```text
magic "CS" (2) | version 1 (1) | type (1) | seq u32 (4) | payload_len u8 (1)
| payload (payload_len) | crc16 (2)
```

CRC is CRC-16/CCITT-FALSE (`0x1021`, init `0xFFFF`) over the 9-byte header and
payload (`crc16("123456789") = 0x29B1`). Maximum packet size is 255 bytes.
Message types: `TELEMETRY=1`, `COMMAND=2`, `ACK=3`, `DEBUG=4`.

| Packet | Payload length | Total length |
|---|---:|---:|
| Telemetry | 69 | 80 |
| ACK | 20 | 31 |
| DEBUG result | 6 | 17 |
| Command `PING`/`DEBUG`/`DEPLOY_PARACHUTE`/`DEPLOY_FINS` | 1 | 12 |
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
`PING=1`, `SET_ARMED=2`, `DEPLOY_PARACHUTE=3`, `DEPLOY_FINS=4`,
`SET_RADIO=5`, `DEBUG=6`.

- `PING`, `DEBUG`, `DEPLOY_PARACHUTE`, `DEPLOY_FINS`: one byte (ID).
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

### DEBUG result payload (6 bytes)

A `DEBUG` command is ACKed immediately, then the firmware runs the hardware
checks from [HARDWARE-CHECKS.md](HARDWARE-CHECKS.md) and sends a `DEBUG`
message with the same sequence number:

| Offset | Field | Type | Meaning |
|---:|---|---|---|
| 0 | `t_ms` | u32 | CanSat uptime when the checks ran |
| 4 | `ok_mask` | u16 | bit `(device_id - 1)` set when that device passed |

The bit numbering matches the diagnostic device IDs: 1 BME688, 2 BMP581,
3 LSM6DSV, 4 MLX90395, 5 SHT45, 6 GNSS, 7 SDCARD, 8 RADIO, 9 SERVO1,
10 SERVO2. The Debug tab shows each as `[OK]` or `[FAIL]`.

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

`RadioSettings.uk_errors()` enforces the UK rules used by the radio tab and
`GroundStation.set_radio()`:

- frequency within 433.05–434.79 MHz;
- power ≤ 10 dBm ERP;
- at more than 1 dBm, calculated duty cycle at the 1 s telemetry period must
  be ≤ 10 % (the default link is ≈71.8 ms per 80-byte packet, ≈7.18 % duty);
- at ≤ 1 dBm continuous operation is allowed.

The radio tab shows airtime and duty cycle live for candidate settings and
marks UK legality before sending; Apply is refused while errors are shown.

## Station behaviour

- Automatic PING/ACK handshake when the link is quiet; link state is
  `connected` (telemetry within 3.5 s), `handshaking` or `disconnected`.
- Commands get sequence numbers and wait for a matching ACK with a 1.5 s
  timeout by default; a timeout is reported as an error in the command log.
  TUI commands run in a background thread so the display stays responsive.
- Telemetry sequence gaps are counted as lost packets; duplicates and
  out-of-order packets are tracked separately. Loss percentage is shown in
  the header and on shutdown.
- Telemetry history (default 100,000 samples), events (2,000), and command
  history (100) are kept in memory and exportable. The TUI keeps the latest
  20,000 samples for its charts and map.
- RSSI/SNR from receiver comment lines are attached to samples and shown in
  the header. CSV columns: `t_ms, seq, temp_c, pressure_hpa, bme_temp_c,
  bme_pressure_hpa, rh_pct, gas_resistance_ohm, sht_temp_c, sht_rh_pct,
  acc_x, acc_y, acc_z, gyr_x, gyr_y, gyr_z, lat, lon, gps_alt_m, sats,
  mag_x, mag_y, mag_z, gas_heater_step, gas_heater_temp_c, state, flags,
  valid_mask, rx_time, rx_unix`.
- The Debug tab reuses the same command/ack/decoder pipeline: opening it once
  with no result sends `DEBUG`; `r` runs it again. The latest result is kept
  in `GroundStation.debug_status()` and rendered as `[OK]`/`[FAIL]` per
  device.

## Tests

```bash
# Ground-station suite inside the Nix dev shell
nix develop .#ground_station --command python3 -m pytest -q tests/test_ground_station.py

# Full repository checks: C host tests, Python suites and ARM syntax check
./run_tests.sh
```

The ground-station tests cover golden protocol vectors, codec/validation,
events, radio/UK duty rules, stream decoding/resync, serial auto-framing,
simulator flight and command semantics, station link/handshake/timeout/loss/
CSV behaviour, and the TUI (all tabs, charts/readouts, ASCII fallback,
confirmations, keys, radio editing/preview/apply/reset, export, logs and
small-terminal handling).
