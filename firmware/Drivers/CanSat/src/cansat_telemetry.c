#include "cansat_telemetry.h"

#include "stm32g4xx_hal.h"

#include <stddef.h>
#include <string.h>

void cansat_telemetry_queue_init(cansat_telemetry_queue_t *queue)
{
  if (queue == NULL)
  {
    return;
  }

  memset(queue, 0, sizeof(*queue));
}

int cansat_telemetry_queue_push(cansat_telemetry_queue_t *queue,
                                const cansat_telemetry_event_t *event)
{
  if ((queue == NULL) || (event == NULL) ||
      (queue->count >= CANSAT_TELEMETRY_QUEUE_SIZE))
  {
    return -1;
  }

  queue->events[queue->head] = *event;
  queue->head = (uint16_t)((queue->head + 1U) % CANSAT_TELEMETRY_QUEUE_SIZE);
  queue->count++;
  return 0;
}

int cansat_telemetry_queue_pop(cansat_telemetry_queue_t *queue,
                               cansat_telemetry_event_t *event)
{
  if ((queue == NULL) || (event == NULL) || (queue->count == 0U))
  {
    return -1;
  }

  *event = queue->events[queue->tail];
  queue->tail = (uint16_t)((queue->tail + 1U) % CANSAT_TELEMETRY_QUEUE_SIZE);
  queue->count--;
  return 0;
}

uint16_t cansat_telemetry_queue_count(const cansat_telemetry_queue_t *queue)
{
  return (queue == NULL) ? 0U : queue->count;
}

void cansat_sd_log_init(cansat_sd_log_t *log, sdcard_t *sd, uint8_t sd_ready)
{
  if (log == NULL)
  {
    return;
  }

  memset(log, 0, sizeof(*log));
  log->sd = sd;
  log->sd_ready = sd_ready;
  log->next_lba = CANSAT_SD_LOG_START_LBA;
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

  if ((log->used + sizeof(*event)) > CANSAT_TELEMETRY_BLOCK_SIZE)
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

  if (log->used < CANSAT_TELEMETRY_BLOCK_SIZE)
  {
    memset(&log->block[log->used], 0,
           (size_t)(CANSAT_TELEMETRY_BLOCK_SIZE - log->used));
  }

  int result = sdcard_write_block(log->sd, log->next_lba, log->block);
  if (result != 0)
  {
    return -2;
  }

  log->next_lba++;
  log->used = 0U;
  memset(log->block, 0, sizeof(log->block));
  return 0;
}

int cansat_log_init_failure(cansat_telemetry_queue_t *queue,
                            cansat_sd_log_t *log,
                            cansat_device_id_t device,
                            uint8_t status)
{
  cansat_telemetry_event_t event;
  memset(&event, 0, sizeof(event));
  event.timestamp_ms = HAL_GetTick();
  event.type = CANSAT_TELEMETRY_INIT_FAILURE;
  event.device = (uint8_t)device;
  event.status = status;

  int queue_result = cansat_telemetry_queue_push(queue, &event);
  int sd_result = cansat_sd_log_append(log, &event);
  if (sd_result == 0)
  {
    sd_result = cansat_sd_log_flush(log);
  }

  return (queue_result == 0) ? sd_result : queue_result;
}

typedef struct
{
  char *buf;
  uint16_t cap;
  uint16_t len;
  uint8_t ok;
} strbuf_t;

static const char csv_header[] =
    "t_ms,seq,temp_c,pressure_hpa,bme_temp_c,bme_pressure_hpa,rh_pct,"
    "gas_resistance_ohm,sht_temp_c,sht_rh_pct,acc_x,acc_y,acc_z,gyr_x,"
    "gyr_y,gyr_z,lat,lon,gps_alt_m,sats,mag_x,mag_y,mag_z\n";

static void sb_init(strbuf_t *sb, char *buf, uint16_t cap)
{
  sb->buf = buf;
  sb->cap = cap;
  sb->len = 0U;
  sb->ok = ((buf != NULL) && (cap > 0U)) ? 1U : 0U;
  if (sb->ok != 0U)
  {
    buf[0] = '\0';
  }
}

static void sb_putc(strbuf_t *sb, char c)
{
  if ((sb->ok == 0U) || ((uint32_t)sb->len + 1U >= (uint32_t)sb->cap))
  {
    sb->ok = 0U;
    return;
  }

  sb->buf[sb->len] = c;
  sb->len++;
  sb->buf[sb->len] = '\0';
}

static void sb_puts(strbuf_t *sb, const char *s)
{
  while ((s != NULL) && (*s != '\0'))
  {
    sb_putc(sb, *s);
    s++;
  }
}

static void sb_put_u32(strbuf_t *sb, uint32_t value)
{
  char tmp[10];
  uint8_t count = 0U;

  do
  {
    tmp[count] = (char)('0' + (value % 10U));
    count++;
    value /= 10U;
  } while (value != 0U);

  while (count > 0U)
  {
    count--;
    sb_putc(sb, tmp[count]);
  }
}

static void sb_put_fixed(strbuf_t *sb, float value, uint8_t decimals)
{
  if ((value != value) || (value > 1000000000.0f) || (value < -1000000000.0f))
  {
    sb_putc(sb, '0');
    return;
  }

  uint32_t scale = 1U;
  for (uint8_t i = 0U; i < decimals; i++)
  {
    scale *= 10U;
  }

  uint8_t negative = (value < 0.0f) ? 1U : 0U;
  float magnitude = (negative != 0U) ? -value : value;
  uint32_t scaled = (uint32_t)((magnitude * (float)scale) + 0.5f);
  uint32_t whole = scaled / scale;
  uint32_t fraction = scaled % scale;

  if ((negative != 0U) && (scaled != 0U))
  {
    sb_putc(sb, '-');
  }
  sb_put_u32(sb, whole);
  if (decimals > 0U)
  {
    sb_putc(sb, '.');
    uint32_t divisor = scale / 10U;
    while (divisor > 0U)
    {
      sb_putc(sb, (char)('0' + ((fraction / divisor) % 10U)));
      divisor /= 10U;
    }
  }
}

static void csv_u32(strbuf_t *sb, uint8_t *first, uint32_t value)
{
  if (*first == 0U)
  {
    sb_putc(sb, ',');
  }
  *first = 0U;
  sb_put_u32(sb, value);
}

static void csv_fixed(strbuf_t *sb,
                      uint8_t *first,
                      uint8_t valid,
                      float value,
                      uint8_t decimals)
{
  if (*first == 0U)
  {
    sb_putc(sb, ',');
  }
  *first = 0U;
  if (valid != 0U)
  {
    sb_put_fixed(sb, value, decimals);
  }
}

static void json_key(strbuf_t *sb, uint8_t *first, const char *key)
{
  if (*first == 0U)
  {
    sb_putc(sb, ',');
  }
  *first = 0U;
  sb_putc(sb, '"');
  sb_puts(sb, key);
  sb_puts(sb, "\":");
}

static void json_u32(strbuf_t *sb,
                     uint8_t *first,
                     const char *key,
                     uint32_t value)
{
  json_key(sb, first, key);
  sb_put_u32(sb, value);
}

static void json_fixed(strbuf_t *sb,
                       uint8_t *first,
                       const char *key,
                       float value,
                       uint8_t decimals)
{
  json_key(sb, first, key);
  sb_put_fixed(sb, value, decimals);
}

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
      (len > CANSAT_TELEMETRY_BLOCK_SIZE))
  {
    return -1;
  }

  if (((uint32_t)log->used + (uint32_t)len) > CANSAT_TELEMETRY_BLOCK_SIZE)
  {
    if (cansat_csv_log_flush(log) != 0)
    {
      return -3;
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
    return -2;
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

  if (log->used < CANSAT_TELEMETRY_BLOCK_SIZE)
  {
    memset(&log->block[log->used], '\n',
           (size_t)(CANSAT_TELEMETRY_BLOCK_SIZE - log->used));
  }

  if (sdcard_write_block(log->sd, log->next_lba, log->block) != 0)
  {
    return -2;
  }

  log->next_lba++;
  log->used = 0U;
  return 0;
}

int cansat_frame_to_csv(const cansat_frame_t *frame,
                        char *out,
                        uint16_t out_size)
{
  if ((frame == NULL) || (out == NULL) || (out_size == 0U))
  {
    return -1;
  }

  strbuf_t sb;
  sb_init(&sb, out, out_size);
  uint8_t first = 1U;
  uint8_t bmp_valid = ((frame->valid_mask & CANSAT_FRAME_BMP581_VALID) != 0U);
  uint8_t bme_valid = ((frame->valid_mask & CANSAT_FRAME_BME688_VALID) != 0U);
  uint8_t imu_valid = ((frame->valid_mask & CANSAT_FRAME_LSM6DSV_VALID) != 0U);
  uint8_t mag_valid = ((frame->valid_mask & CANSAT_FRAME_MLX90395_VALID) != 0U);
  uint8_t sht_valid = ((frame->valid_mask & CANSAT_FRAME_SHT45_VALID) != 0U);
  uint8_t gnss_valid = ((frame->valid_mask & CANSAT_FRAME_GNSS_VALID) != 0U);

  csv_u32(&sb, &first, frame->t_ms);
  csv_u32(&sb, &first, frame->seq);
  csv_fixed(&sb, &first, bmp_valid, frame->bmp581.temp_c, 2U);
  csv_fixed(&sb, &first, bmp_valid, frame->bmp581.pressure_hpa, 2U);
  csv_fixed(&sb, &first, bme_valid, frame->bme688.temp_c, 2U);
  csv_fixed(&sb, &first, bme_valid, frame->bme688.pressure_hpa, 2U);
  csv_fixed(&sb, &first, bme_valid, frame->bme688.rh_pct, 2U);
  csv_fixed(&sb, &first, bme_valid, frame->bme688.gas_resistance_ohm, 1U);
  csv_fixed(&sb, &first, sht_valid, frame->sht45.temp_c, 2U);
  csv_fixed(&sb, &first, sht_valid, frame->sht45.rh_pct, 2U);
  csv_fixed(&sb, &first, imu_valid, frame->imu.acc_x, 3U);
  csv_fixed(&sb, &first, imu_valid, frame->imu.acc_y, 3U);
  csv_fixed(&sb, &first, imu_valid, frame->imu.acc_z, 3U);
  csv_fixed(&sb, &first, imu_valid, frame->imu.gyr_x, 3U);
  csv_fixed(&sb, &first, imu_valid, frame->imu.gyr_y, 3U);
  csv_fixed(&sb, &first, imu_valid, frame->imu.gyr_z, 3U);
  csv_fixed(&sb, &first, gnss_valid, (float)frame->lat_deg, 5U);
  csv_fixed(&sb, &first, gnss_valid, (float)frame->lon_deg, 5U);
  csv_fixed(&sb, &first, gnss_valid, frame->gps_alt_m, 2U);
  if (first == 0U)
  {
    sb_putc(&sb, ',');
  }
  if (gnss_valid != 0U)
  {
    sb_put_u32(&sb, frame->sats);
  }
  sb_putc(&sb, ',');
  if (mag_valid != 0U)
  {
    sb_put_fixed(&sb, frame->mag.mag_x_uT, 2U);
  }
  sb_putc(&sb, ',');
  if (mag_valid != 0U)
  {
    sb_put_fixed(&sb, frame->mag.mag_y_uT, 2U);
  }
  sb_putc(&sb, ',');
  if (mag_valid != 0U)
  {
    sb_put_fixed(&sb, frame->mag.mag_z_uT, 2U);
  }
  sb_putc(&sb, '\n');

  return (sb.ok != 0U) ? (int)sb.len : -1;
}

int cansat_log_frame_csv(cansat_csv_log_t *log,
                         const cansat_frame_t *frame)
{
  char row[CANSAT_CSV_ROW_MAX_SIZE];

  int row_len = cansat_frame_to_csv(frame, row, (uint16_t)sizeof(row));
  if (row_len <= 0)
  {
    return -1;
  }

  int result = cansat_csv_log_append_row(log, row, (uint16_t)row_len);
  if (result == 0)
  {
    result = cansat_csv_log_flush(log);
  }
  return result;
}

static int build_frame_json(const cansat_frame_t *frame,
                            uint32_t seq,
                            char *out,
                            uint16_t out_size,
                            uint8_t include_sats)
{
  strbuf_t sb;
  sb_init(&sb, out, out_size);
  uint8_t first = 1U;
  uint8_t bmp_valid = ((frame->valid_mask & CANSAT_FRAME_BMP581_VALID) != 0U);
  uint8_t bme_valid = ((frame->valid_mask & CANSAT_FRAME_BME688_VALID) != 0U);
  uint8_t imu_valid = ((frame->valid_mask & CANSAT_FRAME_LSM6DSV_VALID) != 0U);
  uint8_t gnss_valid = ((frame->valid_mask & CANSAT_FRAME_GNSS_VALID) != 0U);

  sb_putc(&sb, '{');
  json_u32(&sb, &first, "t_ms", frame->t_ms);
  json_u32(&sb, &first, "seq", seq);

  if (bmp_valid != 0U)
  {
    json_fixed(&sb, &first, "temp_c", frame->bmp581.temp_c, 2U);
    json_fixed(&sb, &first, "pressure_hpa", frame->bmp581.pressure_hpa, 2U);
  }
  if (bme_valid != 0U)
  {
    json_fixed(&sb, &first, "rh_pct", frame->bme688.rh_pct, 2U);
    json_fixed(&sb, &first, "gas_resistance_ohm",
               frame->bme688.gas_resistance_ohm, 1U);
  }
  if (imu_valid != 0U)
  {
    json_fixed(&sb, &first, "acc_x", frame->imu.acc_x, 1U);
    json_fixed(&sb, &first, "acc_y", frame->imu.acc_y, 1U);
    json_fixed(&sb, &first, "acc_z", frame->imu.acc_z, 1U);
    json_fixed(&sb, &first, "gyr_x", frame->imu.gyr_x, 1U);
    json_fixed(&sb, &first, "gyr_y", frame->imu.gyr_y, 1U);
    json_fixed(&sb, &first, "gyr_z", frame->imu.gyr_z, 1U);
  }
  if (gnss_valid != 0U)
  {
    json_fixed(&sb, &first, "lat", (float)frame->lat_deg, 5U);
    json_fixed(&sb, &first, "lon", (float)frame->lon_deg, 5U);
    json_fixed(&sb, &first, "gps_alt_m", frame->gps_alt_m, 1U);
    if (include_sats != 0U)
    {
      json_u32(&sb, &first, "sats", frame->sats);
    }
  }
  sb_putc(&sb, '}');

  return (sb.ok != 0U) ? (int)sb.len : -1;
}

int cansat_frame_to_json(const cansat_frame_t *frame,
                         uint32_t seq,
                         char *out,
                         uint16_t out_size)
{
  if ((frame == NULL) || (out == NULL) || (out_size == 0U))
  {
    return -1;
  }

  int len = build_frame_json(frame, seq, out, out_size, 1U);
  if (len < 0)
  {
    len = build_frame_json(frame, seq, out, out_size, 0U);
  }
  return len;
}

void cansat_tx_queue_init(cansat_tx_queue_t *queue)
{
  if (queue == NULL)
  {
    return;
  }

  memset(queue, 0, sizeof(*queue));
}

int cansat_tx_queue_push(cansat_tx_queue_t *queue,
                         const uint8_t *data,
                         uint16_t len)
{
  if ((queue == NULL) || (data == NULL) || (len == 0U) ||
      (len > CANSAT_TX_PACKET_SIZE) ||
      (queue->count >= CANSAT_TX_QUEUE_SIZE))
  {
    return -1;
  }

  memcpy(queue->packets[queue->head].data, data, len);
  queue->packets[queue->head].len = len;
  queue->head = (uint16_t)((queue->head + 1U) % CANSAT_TX_QUEUE_SIZE);
  queue->count++;
  return 0;
}

int cansat_tx_queue_pop(cansat_tx_queue_t *queue,
                        cansat_tx_packet_t *packet)
{
  if ((queue == NULL) || (packet == NULL) || (queue->count == 0U))
  {
    return -1;
  }

  *packet = queue->packets[queue->tail];
  queue->tail = (uint16_t)((queue->tail + 1U) % CANSAT_TX_QUEUE_SIZE);
  queue->count--;
  return 0;
}

uint16_t cansat_tx_queue_count(const cansat_tx_queue_t *queue)
{
  return (queue == NULL) ? 0U : queue->count;
}

int cansat_telemetry_enqueue_frame(cansat_tx_queue_t *queue,
                                   const cansat_frame_t *frame,
                                   uint32_t seq)
{
  char json[CANSAT_TX_PACKET_SIZE + 1U];

  int len = cansat_frame_to_json(frame,
                                 seq,
                                 json,
                                 (uint16_t)sizeof(json));
  if ((len <= 0) || (len > (int)CANSAT_TX_PACKET_SIZE))
  {
    return -1;
  }

  return cansat_tx_queue_push(queue, (const uint8_t *)json, (uint16_t)len);
}
