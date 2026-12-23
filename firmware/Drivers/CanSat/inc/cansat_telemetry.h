#pragma once

#include "sdcard.h"

#include <stdint.h>

#define CANSAT_TELEMETRY_QUEUE_SIZE      16U
#define CANSAT_SD_LOG_START_LBA          2048U
#define CANSAT_TELEMETRY_BLOCK_SIZE      512U

typedef enum
{
  CANSAT_TELEMETRY_INIT_FAILURE = 1U
} cansat_telemetry_type_t;

typedef enum
{
  CANSAT_DEVICE_BME688 = 1U,
  CANSAT_DEVICE_BMP581,
  CANSAT_DEVICE_LSM6DSV,
  CANSAT_DEVICE_MLX90395,
  CANSAT_DEVICE_SHT45,
  CANSAT_DEVICE_GNSS,
  CANSAT_DEVICE_SDCARD,
  CANSAT_DEVICE_RADIO,
  CANSAT_DEVICE_SERVO1,
  CANSAT_DEVICE_SERVO2
} cansat_device_id_t;

typedef struct
{
  uint32_t timestamp_ms;
  uint8_t type;
  uint8_t device;
  uint8_t status;
  uint8_t reserved;
  uint32_t detail;
} cansat_telemetry_event_t;

typedef struct
{
  cansat_telemetry_event_t events[CANSAT_TELEMETRY_QUEUE_SIZE];
  uint16_t head;
  uint16_t tail;
  uint16_t count;
} cansat_telemetry_queue_t;

typedef struct
{
  sdcard_t *sd;
  uint8_t sd_ready;
  uint8_t block[CANSAT_TELEMETRY_BLOCK_SIZE];
  uint16_t used;
  uint32_t next_lba;
} cansat_sd_log_t;

void cansat_telemetry_queue_init(cansat_telemetry_queue_t *queue);
int cansat_telemetry_queue_push(cansat_telemetry_queue_t *queue,
                                const cansat_telemetry_event_t *event);
int cansat_telemetry_queue_pop(cansat_telemetry_queue_t *queue,
                               cansat_telemetry_event_t *event);
uint16_t cansat_telemetry_queue_count(const cansat_telemetry_queue_t *queue);

void cansat_sd_log_init(cansat_sd_log_t *log, sdcard_t *sd, uint8_t sd_ready);
int cansat_sd_log_append(cansat_sd_log_t *log,
                         const cansat_telemetry_event_t *event);
int cansat_sd_log_flush(cansat_sd_log_t *log);

int cansat_log_init_failure(cansat_telemetry_queue_t *queue,
                            cansat_sd_log_t *log,
                            cansat_device_id_t device,
                            uint8_t status);
