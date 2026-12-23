#include "cansat_event_log.h"

#include <stddef.h>
#include <string.h>

void cansat_sd_log_init(cansat_sd_log_t *log, sdcard_t *sd, uint8_t sd_ready)
{
  if (log == NULL)
  {
    return;
  }

  memset(log, 0, sizeof(*log));
  log->sd = sd;
  log->sd_ready = sd_ready;
  log->next_lba = CANSAT_SD_EVENT_LOG_START_LBA;
}

int cansat_sd_log_append(cansat_sd_log_t *log,
                         const cansat_telemetry_event_t *event)
{
  if ((log == NULL) || (event == NULL))
  {
    return -1;
  }
  if (log->sd_ready == 0U)
  {
    return -2;
  }

  if ((log->used + sizeof(*event)) > CANSAT_SD_BLOCK_SIZE)
  {
    if (cansat_sd_log_flush(log) != 0)
    {
      return -3;
    }
  }

  memcpy(&log->block[log->used], event, sizeof(*event));
  log->used = (uint16_t)(log->used + sizeof(*event));
  return 0;
}

int cansat_sd_log_flush(cansat_sd_log_t *log)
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
    memset(&log->block[log->used], 0,
           (size_t)(CANSAT_SD_BLOCK_SIZE - log->used));
  }

  if (sdcard_write_block(log->sd, log->next_lba, log->block) != 0)
  {
    return -2;
  }

  log->next_lba++;
  log->used = 0U;
  memset(log->block, 0, sizeof(log->block));
  return 0;
}
