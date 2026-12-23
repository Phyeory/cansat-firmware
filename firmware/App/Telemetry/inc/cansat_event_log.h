#pragma once

#include "cansat_config.h"
#include "cansat_event_queue.h"
#include "sdcard.h"

#include <stdint.h>

typedef struct
{
  sdcard_t *sd;
  uint8_t sd_ready;
  uint8_t block[CANSAT_SD_BLOCK_SIZE];
  uint16_t used;
  uint32_t next_lba;
} cansat_sd_log_t;

void cansat_sd_log_init(cansat_sd_log_t *log, sdcard_t *sd, uint8_t sd_ready);
int cansat_sd_log_append(cansat_sd_log_t *log,
                         const cansat_telemetry_event_t *event);
int cansat_sd_log_flush(cansat_sd_log_t *log);
