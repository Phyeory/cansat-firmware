# SD card raw-sector layout and readback

The firmware writes the microSD card as raw 512-byte sectors; there is no
FAT filesystem or PC-readable directory. The layout below is the on-card
contract used by the logger and the host-side readback tool.

| LBA range | Purpose |
|---|---|
| `1024` | One reserved sector used by the SD readback hardware self-check (`cansat_check_sd_readback()`). |
| `2048` onwards | Event log: packed `cansat_telemetry_event_t` records in little-endian STM32 layout, zero-padded at the end of a flushed sector. |
| `4096` onwards | Flight CSV log: contiguous 512-byte sectors holding one UTF-8 CSV stream (see below). |

All other sectors are left unwritten.

## Flight CSV stream (`LBA 4096+`)

- The stream begins with the canonical header line
  `t_ms,seq,temp_c,pressure_hpa,bme_temp_c,bme_pressure_hpa,rh_pct,gas_resistance_ohm,sht_temp_c,sht_rh_pct,acc_x,acc_y,acc_z,gyr_x,gyr_y,gyr_z,lat,lon,gps_alt_m,sats,mag_x,mag_y,mag_z\n`.
- Each 100 ms flight frame appends one newline-terminated CSV row with the
  same 23 columns. Invalid channels are written as empty fields rather than
  fabricated values.
- Rows are buffered in RAM. A sector is written only when the next row would
  not fit in the remaining 512 bytes, or on an explicit
  `cansat_csv_log_flush()` call (the application also flushes once per
  telemetry period, nominally 1 s). A row is never split across sectors.
- The first sector starts with the header. Any unused tail of a flushed
  sector is padded with `\n` (`0x0A`); sectors never written by the logger
  remain erased (`0xFF`) or zero-filled, depending on the card.

## Readback

Use the host readback tool to turn the raw card image or block device into a
normal CSV file:

```bash
python3 analysis/sd_readback.py card.img --out flight.csv
# or from a raw device:
python3 analysis/sd_readback.py /dev/sdX --out flight.csv
```

`analysis/sd_readback.py` reads sectors starting at LBA 4096 until it reaches
an all-`0xFF` or all-`0x00` sector (or an optional `--blocks N` limit),
concatenates the stream, drops the blank padding lines from flushed sectors,
and writes the canonical CSV. The result is accepted directly by `analysis/cansat_data.py`
and every offline estimator/plotter.

An equivalent manual extraction when the number of written sectors is known:

```bash
dd if=card.img of=flight_raw.csv bs=512 skip=4096 count=N status=none
# then remove blank lines added by sector padding
```

The firmware unit tests write a raw-sector image in this layout and the
analysis readback test verifies that the recovered CSV loads through
`CanSatData`.
