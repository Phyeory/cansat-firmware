# Firmware status and return-code conventions

This document defines the return-value contract for project-owned C APIs in `firmware/App/` and `firmware/Drivers/CanSat/`. It does not override STM32 HAL or third-party library conventions.

## Status-returning operations

For initialization, configuration, logging, queue, transmission, and other operation APIs:

| Return | Meaning |
|---:|---|
| `0` | Operation succeeded. |
| `-1` | Operation failed. |

Project APIs use `-1` for all failures rather than exposing different negative values for individual failure causes. A nonzero check is therefore appropriate for these APIs:

```c
if (radio_send(&radio, packet, packet_len) != 0)
{
  /* Handle the failure. */
}
```

## Sensor reads and GNSS polling

Read and poll APIs can report that the call succeeded but no new measurement is available yet:

| Return | Meaning |
|---:|---|
| `1` | A sensor sample was read, or one or more GNSS updates were consumed. |
| `0` | No new sample/update is ready. |
| `-1` | The read or poll failed. |

Some synchronous sensor reads, such as BMP581, LSM6DSV, and SHT45, return `1` when a sample is read and `-1` on failure; they do not currently have a separate not-ready result. `bme688_read()` and `mlx90395_read()` can return `0` when no sample is ready; neither blocks. `max_m10s_poll()` returns `1` when it consumes an update and `0` when there is none.

Check these results explicitly so a pending sample is not treated as an error:

```c
int result = bme688_read(&devices.bme688, &sample);
if (result < 0)
{
  /* Handle the read error. */
}
else if (result == 1)
{
  /* Use the new sample. */
}
/* result == 0: no new sample yet. */
```

## Formatting functions

`cansat_frame_to_csv()`, `cansat_frame_to_json()`, and `cansat_telemetry_event_to_json()` follow the operation convention: they return `0` on success and `-1` on failure. The `written` output parameter receives the number of encoded bytes, excluding the terminating NUL. The CSV byte count includes its newline; the JSON byte count does not include a newline.

```c
uint16_t written = 0U;
if (cansat_frame_to_json(&frame, seq, output, sizeof(output), &written) != 0)
{
  /* Handle the formatting error. */
}
```

## Gas pipeline (`cansat_gas.h`)

The pipeline sits between the BME688 driver and the frame. Its reads never block.

| Function | Return |
|---|---|
| `cansat_gas_init()`, `cansat_gas_set_active()` | `0` on success, `-1` on failure (a sensor that cannot be configured) |
| `cansat_gas_take_sample()` | `1` when a heater-step reading was copied, `0` when none is queued |
| `cansat_gas_take_output()` | `1` when BSEC outputs were copied, `0` when there are none |
| `cansat_gas_take_error()` | `0` when nothing failed, otherwise a `CANSAT_GAS_ERROR_*` code, which is then cleared |
| `bme688_read_scan()` | number of readings copied (up to the maximum given), `0` when none are ready, `-1` on failure |

| Code | Meaning |
|---:|---|
| `CANSAT_GAS_ERROR_READ` (`0x01`) | Reading the sensor failed. |
| `CANSAT_GAS_ERROR_BSEC` (`0x02`) | A Bosch BSEC call failed; the heater profile runs instead. |

A failing sensor read is reported at most once per second. `cansat_app.c`
passes each code on as the `status` of a `CANSAT_DEVICE_BME688` runtime
failure event.

## Diagnostic events

Init and runtime failures are queued as `cansat_telemetry_event_t` records with `type` `CANSAT_TELEMETRY_INIT_FAILURE` (1) or `CANSAT_TELEMETRY_RUNTIME_FAILURE` (2). `device` uses `cansat_device_id_t` (sensors 1–6, `SDCARD`, `RADIO`, `SERVO1`, `SERVO2`, `ACTUATOR`, `STATE_MACHINE`, `GROUND_CAL`, `CSV_LOG`, `TELEMETRY`); `status` holds the failed operation's return value and `detail` carries an operation-specific code. `cansat_telemetry_event_to_json()` emits `t_ms`, `type`, `device`, `status`, and `detail`.

## Values that are not status codes

Not every integer return is a status. Functions such as queue-count queries return a count, and `cansat_state_get()` returns a flight-state enum. Do not interpret those values as success/failure codes.

STM32 HAL calls, CMSIS/vendor libraries, and the vendored Bosch BME68x API retain their own return conventions. Convert their results to the project convention at the project-owned driver boundary rather than changing upstream interfaces.
