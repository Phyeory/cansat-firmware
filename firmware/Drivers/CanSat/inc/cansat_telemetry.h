#pragma once

#include "bme688.h"
#include "bmp581.h"
#include "lsm6dsv.h"
#include "mlx90395.h"
#include "sdcard.h"
#include "sht45.h"

#include <stdint.h>

#define CANSAT_SAMPLE_PERIOD_MS          100U
#define CANSAT_TELEMETRY_PERIOD_MS       1000U
#define CANSAT_TELEMETRY_QUEUE_SIZE      16U
#define CANSAT_SD_LOG_START_LBA          2048U
#define CANSAT_SD_CSV_START_LBA          4096U
#define CANSAT_TELEMETRY_BLOCK_SIZE      512U
#define CANSAT_CSV_ROW_MAX_SIZE          512U
#define CANSAT_TX_QUEUE_SIZE             4U
#define CANSAT_TX_PACKET_SIZE            255U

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

typedef enum
{
  CANSAT_FRAME_BMP581_VALID = (1U << 0),
  CANSAT_FRAME_BME688_VALID = (1U << 1),
  CANSAT_FRAME_LSM6DSV_VALID = (1U << 2),
  CANSAT_FRAME_MLX90395_VALID = (1U << 3),
  CANSAT_FRAME_SHT45_VALID = (1U << 4),
  CANSAT_FRAME_GNSS_VALID = (1U << 5)
} cansat_frame_valid_t;

typedef struct
{
  uint32_t t_ms;
  uint32_t seq;
  uint8_t valid_mask;
  bmp581_data_t bmp581;
  bme688_data_t bme688;
  lsm6dsv_data_t imu;
  mlx90395_data_t mag;
  sht45_data_t sht45;
  double lat_deg;
  double lon_deg;
  float gps_alt_m;
  uint8_t sats;
} cansat_frame_t;

typedef struct
{
  sdcard_t *sd;
  uint8_t sd_ready;
  uint8_t header_written;
  uint8_t block[CANSAT_TELEMETRY_BLOCK_SIZE];
  uint16_t used;
  uint32_t next_lba;
} cansat_csv_log_t;

typedef struct
{
  uint8_t data[CANSAT_TX_PACKET_SIZE];
  uint16_t len;
} cansat_tx_packet_t;

typedef struct
{
  cansat_tx_packet_t packets[CANSAT_TX_QUEUE_SIZE];
  uint16_t head;
  uint16_t tail;
  uint16_t count;
} cansat_tx_queue_t;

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

void cansat_csv_log_init(cansat_csv_log_t *log, sdcard_t *sd, uint8_t sd_ready);
int cansat_csv_log_append_row(cansat_csv_log_t *log,
                              const char *row,
                              uint16_t len);
int cansat_csv_log_flush(cansat_csv_log_t *log);
int cansat_frame_to_csv(const cansat_frame_t *frame,
                        char *out,
                        uint16_t out_size);
int cansat_log_frame_csv(cansat_csv_log_t *log,
                         const cansat_frame_t *frame);
int cansat_frame_to_json(const cansat_frame_t *frame,
                         uint32_t seq,
                         char *out,
                         uint16_t out_size);

void cansat_tx_queue_init(cansat_tx_queue_t *queue);
int cansat_tx_queue_push(cansat_tx_queue_t *queue,
                         const uint8_t *data,
                         uint16_t len);
int cansat_tx_queue_pop(cansat_tx_queue_t *queue,
                        cansat_tx_packet_t *packet);
uint16_t cansat_tx_queue_count(const cansat_tx_queue_t *queue);
int cansat_telemetry_enqueue_frame(cansat_tx_queue_t *queue,
                                   const cansat_frame_t *frame,
                                   uint32_t seq);
