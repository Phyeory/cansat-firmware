#include "cansat_telemetry_format.h"

#include <stddef.h>

typedef struct
{
  char *buf;
  uint16_t cap;
  uint16_t len;
  uint8_t ok;
} strbuf_t;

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

/* Trailing optional columns: always emit the separator, the value only when valid. */
static void csv_opt_fixed(strbuf_t *sb, uint8_t valid, float value, uint8_t decimals)
{
  sb_putc(sb, ',');
  if (valid != 0U)
  {
    sb_put_fixed(sb, value, decimals);
  }
}

static void csv_opt_u32(strbuf_t *sb, uint8_t valid, uint32_t value)
{
  sb_putc(sb, ',');
  if (valid != 0U)
  {
    sb_put_u32(sb, value);
  }
}

static void csv_bsec(strbuf_t *sb, const cansat_bsec_output_t *bsec)
{
  uint16_t mask = bsec->valid_mask;

  csv_opt_fixed(sb, (uint8_t)((mask & CANSAT_BSEC_VALID_IAQ) != 0U), bsec->iaq, 2U);
  csv_opt_u32(sb, (uint8_t)((mask & CANSAT_BSEC_VALID_IAQ) != 0U), bsec->iaq_accuracy);
  csv_opt_fixed(sb, (uint8_t)((mask & CANSAT_BSEC_VALID_STATIC_IAQ) != 0U), bsec->static_iaq, 2U);
  csv_opt_fixed(sb, (uint8_t)((mask & CANSAT_BSEC_VALID_CO2) != 0U), bsec->co2_equivalent_ppm, 1U);
  csv_opt_fixed(sb, (uint8_t)((mask & CANSAT_BSEC_VALID_VOC) != 0U), bsec->breath_voc_equivalent_ppm, 3U);
  csv_opt_fixed(sb, (uint8_t)((mask & CANSAT_BSEC_VALID_GAS_PERCENTAGE) != 0U), bsec->gas_percentage, 1U);
  csv_opt_fixed(sb, (uint8_t)((mask & CANSAT_BSEC_VALID_COMP_GAS) != 0U), bsec->compensated_gas_ohm, 1U);
  csv_opt_u32(sb, (uint8_t)((mask & CANSAT_BSEC_VALID_STABILIZED) != 0U), bsec->stabilization_status);
  csv_opt_u32(sb, (uint8_t)((mask & CANSAT_BSEC_VALID_RUN_IN) != 0U), bsec->run_in_status);
#if CANSAT_CSV_HAS_GAS_CLASSES
  for (uint8_t i = 0U; i < 4U; i++)
  {
    csv_opt_fixed(sb, (uint8_t)((mask & CANSAT_BSEC_VALID_GAS_ESTIMATE) != 0U), bsec->gas_estimate[i], 3U);
  }
  csv_opt_u32(sb, (uint8_t)((mask & CANSAT_BSEC_VALID_GAS_EST_ACC) != 0U), bsec->gas_estimate_accuracy);
#endif
}

int cansat_frame_to_csv(const cansat_frame_t *frame,
                        char *out,
                        uint16_t out_size,
                        uint16_t *written)
{
  if ((frame == NULL) || (out == NULL) || (out_size == 0U) ||
      (written == NULL))
  {
    return -1;
  }

  *written = 0U;
  strbuf_t sb;
  sb_init(&sb, out, out_size);
  uint8_t first = 1U;
  uint8_t bmp_valid = ((frame->valid_mask & CANSAT_FRAME_BMP581_VALID) != 0U);
  uint8_t bme_valid = ((frame->valid_mask & CANSAT_FRAME_BME688_VALID) != 0U);
  uint8_t imu_valid = ((frame->valid_mask & CANSAT_FRAME_LSM6DSV_VALID) != 0U);
  uint8_t mag_valid = ((frame->valid_mask & CANSAT_FRAME_MLX90395_VALID) != 0U);
  uint8_t sht_valid = ((frame->valid_mask & CANSAT_FRAME_SHT45_VALID) != 0U);
  uint8_t gnss_valid = ((frame->valid_mask & CANSAT_FRAME_GNSS_VALID) != 0U);
  uint8_t bme_gas_valid = (uint8_t)(bme_valid & frame->bme688.gas_valid);

  csv_u32(&sb, &first, frame->t_ms);
  csv_u32(&sb, &first, frame->seq);
  csv_fixed(&sb, &first, bmp_valid, frame->bmp581.temp_c, 2U);
  csv_fixed(&sb, &first, bmp_valid, frame->bmp581.pressure_hpa, 2U);
  csv_fixed(&sb, &first, bme_valid, frame->bme688.temp_c, 2U);
  csv_fixed(&sb, &first, bme_valid, frame->bme688.pressure_hpa, 2U);
  csv_fixed(&sb, &first, bme_valid, frame->bme688.rh_pct, 2U);
  csv_fixed(&sb, &first, bme_gas_valid, frame->bme688.gas_resistance_ohm, 1U);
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
  csv_opt_u32(&sb, bme_valid, frame->bme688.heater_step);
  csv_opt_fixed(&sb, bme_valid, (float)frame->gas_heater_temp_c, 0U);
  csv_bsec(&sb, &frame->bsec);
  sb_putc(&sb, '\n');

  if (sb.ok == 0U)
  {
    return -1;
  }

  *written = sb.len;
  return 0;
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
  uint8_t sht_valid = ((frame->valid_mask & CANSAT_FRAME_SHT45_VALID) != 0U);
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
    json_fixed(&sb, &first, "bme_temp_c", frame->bme688.temp_c, 2U);
    json_fixed(&sb, &first, "bme_pressure_hpa", frame->bme688.pressure_hpa, 2U);
    json_fixed(&sb, &first, "rh_pct", frame->bme688.rh_pct, 2U);
    if (frame->bme688.gas_valid != 0U)
    {
      json_fixed(&sb, &first, "gas_resistance_ohm",
                 frame->bme688.gas_resistance_ohm, 1U);
    }
  }
  if (sht_valid != 0U)
  {
    json_fixed(&sb, &first, "sht_temp_c", frame->sht45.temp_c, 2U);
    json_fixed(&sb, &first, "sht_rh_pct", frame->sht45.rh_pct, 2U);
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
                         uint16_t out_size,
                         uint16_t *written)
{
  if ((frame == NULL) || (out == NULL) || (out_size == 0U) ||
      (written == NULL))
  {
    return -1;
  }

  *written = 0U;
  int len = build_frame_json(frame, seq, out, out_size, 1U);
  if (len < 0)
  {
    len = build_frame_json(frame, seq, out, out_size, 0U);
  }
  if (len < 0)
  {
    return -1;
  }

  *written = (uint16_t)len;
  return 0;
}

int cansat_telemetry_event_to_json(const cansat_telemetry_event_t *event,
                                   char *out,
                                   uint16_t out_size,
                                   uint16_t *written)
{
  if ((event == NULL) || (out == NULL) || (out_size == 0U) ||
      (written == NULL))
  {
    return -1;
  }

  *written = 0U;
  strbuf_t sb;
  sb_init(&sb, out, out_size);
  uint8_t first = 1U;

  sb_putc(&sb, '{');
  json_u32(&sb, &first, "t_ms", event->timestamp_ms);
  json_u32(&sb, &first, "type", event->type);
  json_u32(&sb, &first, "device", event->device);
  json_u32(&sb, &first, "status", event->status);
  json_u32(&sb, &first, "detail", event->detail);
  sb_putc(&sb, '}');

  if (sb.ok == 0U)
  {
    return -1;
  }
  *written = sb.len;
  return 0;
}
