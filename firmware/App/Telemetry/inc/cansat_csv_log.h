#pragma once

#include "cansat_config.h"
#include "cansat_frame.h"
#include "sdcard.h"

#include <stdint.h>

typedef struct
{
  sdcard_t *sd;
  uint8_t sd_ready;
  uint8_t header_written;
  uint8_t block[CANSAT_SD_BLOCK_SIZE];
  uint16_t used;
  uint32_t next_lba;
} cansat_csv_log_t;

void cansat_csv_log_init(cansat_csv_log_t *log, sdcard_t *sd, uint8_t sd_ready);
int cansat_csv_log_append_row(cansat_csv_log_t *log,
                              const char *row,
                              uint16_t len);
int cansat_csv_log_flush(cansat_csv_log_t *log);
int cansat_log_frame_csv(cansat_csv_log_t *log,
                         const cansat_frame_t *frame);
