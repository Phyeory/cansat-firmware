#pragma once

#include "cansat_config.h"

#include <stdint.h>

typedef enum
{
  CANSAT_TELEMETRY_INIT_FAILURE = 1U,
  CANSAT_TELEMETRY_RUNTIME_FAILURE = 2U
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
  CANSAT_DEVICE_SERVO2,
  CANSAT_DEVICE_ACTUATOR,
  CANSAT_DEVICE_STATE_MACHINE,
  CANSAT_DEVICE_GROUND_CAL,
  CANSAT_DEVICE_CSV_LOG,
  CANSAT_DEVICE_TELEMETRY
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
  cansat_telemetry_event_t events[CANSAT_EVENT_QUEUE_SIZE];
  uint16_t head;
  uint16_t tail;
  uint16_t count;
} cansat_telemetry_queue_t;

void cansat_telemetry_queue_init(cansat_telemetry_queue_t *queue);
int cansat_telemetry_queue_push(cansat_telemetry_queue_t *queue,
                                const cansat_telemetry_event_t *event);
int cansat_telemetry_queue_pop(cansat_telemetry_queue_t *queue,
                               cansat_telemetry_event_t *event);
uint16_t cansat_telemetry_queue_count(const cansat_telemetry_queue_t *queue);
