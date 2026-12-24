#include "cansat_csv_log.h"

#include "cansat_telemetry_format.h"

#include <stddef.h>
#include <string.h>

static const char csv_header[] =
    "t_ms,seq,temp_c,pressure_hpa,bme_temp_c,bme_pressure_hpa,rh_pct,"
    "gas_resistance_ohm,sht_temp_c,sht_rh_pct,acc_x,acc_y,acc_z,gyr_x,"
    "gyr_y,gyr_z,lat,lon,gps_alt_m,sats,mag_x,mag_y,mag_z\n";

void cansat_csv_log_init(cansat_csv_log_t *log, sdcard_t *sd, uint8_t sd_ready)
{
  if (log == NULL)
  {
    return;
  }

  memset(log, 0, sizeof(*log));
  log->sd = sd;
  log->sd_ready = sd_ready;
  log->next_lba = CANSAT_SD_CSV_START_LBA;
}

static int csv_append_bytes(cansat_csv_log_t *log,
                            const char *data,
                            uint16_t len)
{
  if ((log == NULL) || (data == NULL) || (len == 0U) ||
      (len > CANSAT_SD_BLOCK_SIZE))
  {
    return -1;
  }

  if (((uint32_t)log->used + (uint32_t)len) > CANSAT_SD_BLOCK_SIZE)
  {
    if (cansat_csv_log_flush(log) != 0)
    {
      return -1;
    }
  }

  memcpy(&log->block[log->used], data, len);
  log->used = (uint16_t)(log->used + len);
  return 0;
}

int cansat_csv_log_append_row(cansat_csv_log_t *log,
                              const char *row,
                              uint16_t len)
{
  if ((log == NULL) || (row == NULL) || (len == 0U))
  {
    return -1;
  }
  if (log->sd_ready == 0U)
  {
    return -1;
  }

  if (log->header_written == 0U)
  {
    int header_result = csv_append_bytes(log,
                                         csv_header,
                                         (uint16_t)(sizeof(csv_header) - 1U));
    if (header_result != 0)
    {
      return header_result;
    }
    log->header_written = 1U;
  }

  return csv_append_bytes(log, row, len);
}

int cansat_csv_log_flush(cansat_csv_log_t *log)
{
  if ((log == NULL) || (log->sd == NULL) || (log->sd_ready == 0U))
  {
    return -1;
  }
  if (log->used == 0U)
  {
    return 0;
  }

  if (log->used < CANSAT_SD_BLOCK_SIZE)
  {
    memset(&log->block[log->used], '\n',
           (size_t)(CANSAT_SD_BLOCK_SIZE - log->used));
  }

  if (sdcard_write_block(log->sd, log->next_lba, log->block) != 0)
  {
    return -1;
  }

  log->next_lba++;
  log->used = 0U;
  return 0;
}

int cansat_log_frame_csv(cansat_csv_log_t *log,
                         const cansat_frame_t *frame)
{
  char row[CANSAT_CSV_ROW_MAX_SIZE];

  uint16_t row_len = 0U;
  if (cansat_frame_to_csv(frame, row, (uint16_t)sizeof(row), &row_len) != 0)
  {
    return -1;
  }

  int result = cansat_csv_log_append_row(log, row, row_len);
  if (result == 0)
  {
    result = cansat_csv_log_flush(log);
  }
  return result;
}
