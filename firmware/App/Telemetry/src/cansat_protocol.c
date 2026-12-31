#include "cansat_protocol.h"

#include <stddef.h>
#include <string.h>

static void put_u16(uint8_t *out, uint16_t value)
{
  out[0] = (uint8_t)(value & 0xFFU);
  out[1] = (uint8_t)((value >> 8) & 0xFFU);
}

static void put_u32(uint8_t *out, uint32_t value)
{
  out[0] = (uint8_t)(value & 0xFFU);
  out[1] = (uint8_t)((value >> 8) & 0xFFU);
  out[2] = (uint8_t)((value >> 16) & 0xFFU);
  out[3] = (uint8_t)((value >> 24) & 0xFFU);
}

static uint16_t get_u16(const uint8_t *in)
{
  return (uint16_t)((uint16_t)in[0] | ((uint16_t)in[1] << 8));
}

static uint32_t get_u32(const uint8_t *in)
{
  return (uint32_t)in[0] |
         ((uint32_t)in[1] << 8) |
         ((uint32_t)in[2] << 16) |
         ((uint32_t)in[3] << 24);
}

static int16_t scale_i16(float value, float scale)
{
  if (value != value)
  {
    return 0;
  }
  double scaled = (double)value * (double)scale;
  if (scaled > 32767.0)
  {
    return 32767;
  }
  if (scaled < -32768.0)
  {
    return -32768;
  }
  return (int16_t)((scaled >= 0.0) ? (scaled + 0.5) : (scaled - 0.5));
}

static uint16_t scale_u16(float value, float scale)
{
  if (value != value)
  {
    return 0U;
  }
  double scaled = (double)value * (double)scale;
  if (scaled < 0.0)
  {
    return 0U;
  }
  if (scaled > 65535.0)
  {
    return 65535U;
  }
  return (uint16_t)(scaled + 0.5);
}

static uint32_t scale_u32(float value, float scale)
{
  if (value != value)
  {
    return 0U;
  }
  double scaled = (double)value * (double)scale;
  if (scaled < 0.0)
  {
    return 0U;
  }
  if (scaled > 4294967295.0)
  {
    return 0xFFFFFFFFU;
  }
  return (uint32_t)(scaled + 0.5);
}

static int32_t scale_i32(double value, double scale)
{
  if (value != value)
  {
    return 0;
  }
  double scaled = value * scale;
  if (scaled > 2147483647.0)
  {
    return 2147483647;
  }
  if (scaled < -2147483648.0)
  {
    return (int32_t)0x80000000U;
  }
  return (int32_t)((scaled >= 0.0) ? (scaled + 0.5) : (scaled - 0.5));
}

uint16_t cansat_protocol_crc16(const uint8_t *data, uint16_t len)
{
  uint16_t crc = 0xFFFFU;

  if (data == NULL)
  {
    return crc;
  }
  for (uint16_t i = 0U; i < len; i++)
  {
    crc ^= (uint16_t)((uint16_t)data[i] << 8);
    for (uint8_t bit = 0U; bit < 8U; bit++)
    {
      if ((crc & 0x8000U) != 0U)
      {
        crc = (uint16_t)((crc << 1) ^ 0x1021U);
      }
      else
      {
        crc = (uint16_t)(crc << 1);
      }
    }
  }
  return crc;
}

static int encode_packet(uint8_t msg_type,
                         uint32_t seq,
                         const uint8_t *payload,
                         uint8_t payload_len,
                         uint8_t *out,
                         uint16_t out_size,
                         uint16_t *written)
{
  uint16_t total = (uint16_t)(CANSAT_PROTOCOL_HEADER_SIZE + payload_len +
                              CANSAT_PROTOCOL_CRC_SIZE);

  if ((out == NULL) || (written == NULL) || (out_size < total) ||
      ((payload_len > 0U) && (payload == NULL)) ||
      (total > CANSAT_PROTOCOL_MAX_PACKET))
  {
    return -1;
  }

  out[0] = CANSAT_PROTOCOL_MAGIC_0;
  out[1] = CANSAT_PROTOCOL_MAGIC_1;
  out[2] = CANSAT_PROTOCOL_VERSION;
  out[3] = msg_type;
  put_u32(&out[4], seq);
  out[8] = payload_len;
  if (payload_len > 0U)
  {
    memcpy(&out[CANSAT_PROTOCOL_HEADER_SIZE], payload, payload_len);
  }
  uint16_t crc = cansat_protocol_crc16(out, (uint16_t)(total - CANSAT_PROTOCOL_CRC_SIZE));
  put_u16(&out[total - CANSAT_PROTOCOL_CRC_SIZE], crc);
  *written = total;
  return 0;
}

static int decode_packet(const uint8_t *data,
                         uint16_t len,
                         uint8_t expected_type,
                         const uint8_t **payload,
                         uint8_t *payload_len)
{
  if ((data == NULL) || (payload == NULL) || (payload_len == NULL) ||
      (len < (CANSAT_PROTOCOL_HEADER_SIZE + CANSAT_PROTOCOL_CRC_SIZE)) ||
      (len > CANSAT_PROTOCOL_MAX_PACKET))
  {
    return -1;
  }
  if ((data[0] != CANSAT_PROTOCOL_MAGIC_0) ||
      (data[1] != CANSAT_PROTOCOL_MAGIC_1) ||
      (data[2] != CANSAT_PROTOCOL_VERSION) ||
      (data[3] != expected_type))
  {
    return -1;
  }
  uint8_t plen = data[8];
  uint16_t total = (uint16_t)(CANSAT_PROTOCOL_HEADER_SIZE + plen +
                              CANSAT_PROTOCOL_CRC_SIZE);
  if (total != len)
  {
    return -1;
  }
  uint16_t expected_crc = get_u16(&data[len - CANSAT_PROTOCOL_CRC_SIZE]);
  if (cansat_protocol_crc16(data,
                            (uint16_t)(len - CANSAT_PROTOCOL_CRC_SIZE)) != expected_crc)
  {
    return -1;
  }
  *payload = &data[CANSAT_PROTOCOL_HEADER_SIZE];
  *payload_len = plen;
  return 0;
}

int cansat_protocol_encode_telemetry(const cansat_frame_t *frame,
                                     uint8_t state,
                                     uint8_t flags,
                                     uint32_t seq,
                                     uint8_t *out,
                                     uint16_t out_size,
                                     uint16_t *written)
{
  uint8_t p[CANSAT_PROTOCOL_TELEMETRY_PAYLOAD];

  if ((frame == NULL) || (out == NULL) || (written == NULL))
  {
    return -1;
  }
  memset(p, 0, sizeof(p));

  uint8_t valid = frame->valid_mask;
  uint8_t bmp_valid = ((valid & CANSAT_FRAME_BMP581_VALID) != 0U) ? 1U : 0U;
  uint8_t bme_valid = ((valid & CANSAT_FRAME_BME688_VALID) != 0U) ? 1U : 0U;
  uint8_t imu_valid = ((valid & CANSAT_FRAME_LSM6DSV_VALID) != 0U) ? 1U : 0U;
  uint8_t mag_valid = ((valid & CANSAT_FRAME_MLX90395_VALID) != 0U) ? 1U : 0U;
  uint8_t sht_valid = ((valid & CANSAT_FRAME_SHT45_VALID) != 0U) ? 1U : 0U;
  uint8_t gnss_valid = ((valid & CANSAT_FRAME_GNSS_VALID) != 0U) ? 1U : 0U;
  uint8_t gas_valid = (uint8_t)(bme_valid & ((frame->bme688.gas_valid != 0U) ? 1U : 0U));

  if (gas_valid != 0U)
  {
    flags |= CANSAT_PROTOCOL_FLAG_GAS_VALID;
  }
  else
  {
    flags &= (uint8_t)~CANSAT_PROTOCOL_FLAG_GAS_VALID;
  }

  put_u32(&p[0], frame->t_ms);
  p[4] = state;
  p[5] = flags;
  p[6] = valid;
  put_u16(&p[7], (uint16_t)scale_i16(bmp_valid ? frame->bmp581.temp_c : 0.0f, 100.0f));
  put_u32(&p[9], scale_u32(bmp_valid ? frame->bmp581.pressure_hpa : 0.0f, 100.0f));
  put_u16(&p[13], (uint16_t)scale_i16(bme_valid ? frame->bme688.temp_c : 0.0f, 100.0f));
  put_u32(&p[15], scale_u32(bme_valid ? frame->bme688.pressure_hpa : 0.0f, 100.0f));
  put_u16(&p[19], scale_u16(bme_valid ? frame->bme688.rh_pct : 0.0f, 100.0f));
  put_u32(&p[21], scale_u32(gas_valid ? frame->bme688.gas_resistance_ohm : 0.0f, 1.0f));
  put_u16(&p[25], (uint16_t)scale_i16(sht_valid ? frame->sht45.temp_c : 0.0f, 100.0f));
  put_u16(&p[27], scale_u16(sht_valid ? frame->sht45.rh_pct : 0.0f, 100.0f));
  put_u16(&p[29], (uint16_t)scale_i16(imu_valid ? frame->imu.acc_x : 0.0f, 100.0f));
  put_u16(&p[31], (uint16_t)scale_i16(imu_valid ? frame->imu.acc_y : 0.0f, 100.0f));
  put_u16(&p[33], (uint16_t)scale_i16(imu_valid ? frame->imu.acc_z : 0.0f, 100.0f));
  put_u16(&p[35], (uint16_t)scale_i16(imu_valid ? frame->imu.gyr_x : 0.0f, 10.0f));
  put_u16(&p[37], (uint16_t)scale_i16(imu_valid ? frame->imu.gyr_y : 0.0f, 10.0f));
  put_u16(&p[39], (uint16_t)scale_i16(imu_valid ? frame->imu.gyr_z : 0.0f, 10.0f));
  put_u32(&p[41], (uint32_t)scale_i32(gnss_valid ? frame->lat_deg : 0.0, 10000000.0));
  put_u32(&p[45], (uint32_t)scale_i32(gnss_valid ? frame->lon_deg : 0.0, 10000000.0));
  put_u32(&p[49], (uint32_t)scale_i32(gnss_valid ? (double)frame->gps_alt_m : 0.0, 100.0));
  p[53] = gnss_valid ? frame->sats : 0U;
  put_u32(&p[54], (uint32_t)scale_i32(mag_valid ? (double)frame->mag.mag_x_uT : 0.0, 10.0));
  put_u32(&p[58], (uint32_t)scale_i32(mag_valid ? (double)frame->mag.mag_y_uT : 0.0, 10.0));
  put_u32(&p[62], (uint32_t)scale_i32(mag_valid ? (double)frame->mag.mag_z_uT : 0.0, 10.0));
  p[66] = bme_valid ? frame->bme688.heater_step : 0U;
  put_u16(&p[67], scale_u16(bme_valid ? (float)frame->gas_heater_temp_c : 0.0f, 1.0f));

  return encode_packet(CANSAT_PROTOCOL_MSG_TELEMETRY,
                       seq,
                       p,
                       (uint8_t)CANSAT_PROTOCOL_TELEMETRY_PAYLOAD,
                       out,
                       out_size,
                       written);
}

int cansat_protocol_decode_telemetry(const uint8_t *data,
                                     uint16_t len,
                                     cansat_protocol_telemetry_t *telemetry)
{
  const uint8_t *p = NULL;
  uint8_t plen = 0U;

  if ((telemetry == NULL) ||
      (decode_packet(data, len, CANSAT_PROTOCOL_MSG_TELEMETRY, &p, &plen) != 0) ||
      (plen != CANSAT_PROTOCOL_TELEMETRY_PAYLOAD))
  {
    return -1;
  }
  memset(telemetry, 0, sizeof(*telemetry));
  telemetry->seq = get_u32(&data[4]);
  telemetry->t_ms = get_u32(&p[0]);
  telemetry->state = p[4];
  telemetry->flags = p[5];
  telemetry->valid_mask = p[6];
  telemetry->temp_c = (float)(int16_t)get_u16(&p[7]) / 100.0f;
  telemetry->pressure_hpa = (float)get_u32(&p[9]) / 100.0f;
  telemetry->bme_temp_c = (float)(int16_t)get_u16(&p[13]) / 100.0f;
  telemetry->bme_pressure_hpa = (float)get_u32(&p[15]) / 100.0f;
  telemetry->rh_pct = (float)get_u16(&p[19]) / 100.0f;
  telemetry->gas_resistance_ohm = (float)get_u32(&p[21]);
  telemetry->sht_temp_c = (float)(int16_t)get_u16(&p[25]) / 100.0f;
  telemetry->sht_rh_pct = (float)get_u16(&p[27]) / 100.0f;
  telemetry->acc_x = (float)(int16_t)get_u16(&p[29]) / 100.0f;
  telemetry->acc_y = (float)(int16_t)get_u16(&p[31]) / 100.0f;
  telemetry->acc_z = (float)(int16_t)get_u16(&p[33]) / 100.0f;
  telemetry->gyr_x = (float)(int16_t)get_u16(&p[35]) / 10.0f;
  telemetry->gyr_y = (float)(int16_t)get_u16(&p[37]) / 10.0f;
  telemetry->gyr_z = (float)(int16_t)get_u16(&p[39]) / 10.0f;
  telemetry->lat_deg = (double)(int32_t)get_u32(&p[41]) / 10000000.0;
  telemetry->lon_deg = (double)(int32_t)get_u32(&p[45]) / 10000000.0;
  telemetry->gps_alt_m = (float)(int32_t)get_u32(&p[49]) / 100.0f;
  telemetry->sats = p[53];
  telemetry->mag_x_uT = (float)(int32_t)get_u32(&p[54]) / 10.0f;
  telemetry->mag_y_uT = (float)(int32_t)get_u32(&p[58]) / 10.0f;
  telemetry->mag_z_uT = (float)(int32_t)get_u32(&p[62]) / 10.0f;
  telemetry->gas_heater_step = p[66];
  telemetry->gas_heater_temp_c = get_u16(&p[67]);
  return 0;
}

int cansat_protocol_encode_command(const cansat_protocol_command_t *command,
                                   uint8_t *out,
                                   uint16_t out_size,
                                   uint16_t *written)
{
  uint8_t p[CANSAT_PROTOCOL_COMMAND_MAX_PAYLOAD];
  uint8_t plen = 0U;

  if ((command == NULL) || (out == NULL) || (written == NULL))
  {
    return -1;
  }
  memset(p, 0, sizeof(p));
  p[0] = command->id;

  switch (command->id)
  {
  case CANSAT_PROTOCOL_CMD_PING:
  case CANSAT_PROTOCOL_CMD_DEPLOY_PARACHUTE:
  case CANSAT_PROTOCOL_CMD_DEPLOY_FINS:
  case CANSAT_PROTOCOL_CMD_DEBUG:
    plen = 1U;
    break;
  case CANSAT_PROTOCOL_CMD_SET_ARMED:
    p[1] = (command->armed != 0U) ? 1U : 0U;
    plen = 2U;
    break;
  case CANSAT_PROTOCOL_CMD_SET_RADIO:
    put_u32(&p[1], command->frequency_hz);
    p[5] = command->power_dbm;
    put_u16(&p[6], command->bandwidth_khz);
    p[8] = command->spreading_factor;
    p[9] = command->coding_rate_num;
    p[10] = command->coding_rate_den;
    p[11] = command->sync_word;
    p[12] = command->crc_on;
    plen = 13U;
    break;
  default:
    plen = 1U;
    break;
  }

  return encode_packet(CANSAT_PROTOCOL_MSG_COMMAND,
                       command->seq,
                       p,
                       plen,
                       out,
                       out_size,
                       written);
}

int cansat_protocol_decode_command(const uint8_t *data,
                                   uint16_t len,
                                   cansat_protocol_command_t *command)
{
  const uint8_t *p = NULL;
  uint8_t plen = 0U;

  if ((command == NULL) ||
      (decode_packet(data, len, CANSAT_PROTOCOL_MSG_COMMAND, &p, &plen) != 0) ||
      (plen < 1U))
  {
    return -1;
  }
  memset(command, 0, sizeof(*command));
  command->seq = get_u32(&data[4]);
  command->id = p[0];

  switch (command->id)
  {
  case CANSAT_PROTOCOL_CMD_PING:
  case CANSAT_PROTOCOL_CMD_DEPLOY_PARACHUTE:
  case CANSAT_PROTOCOL_CMD_DEPLOY_FINS:
  case CANSAT_PROTOCOL_CMD_DEBUG:
    if (plen != 1U)
    {
      return -1;
    }
    break;
  case CANSAT_PROTOCOL_CMD_SET_ARMED:
    if (plen != 2U)
    {
      return -1;
    }
    command->armed = (p[1] != 0U) ? 1U : 0U;
    break;
  case CANSAT_PROTOCOL_CMD_SET_RADIO:
    if (plen != 13U)
    {
      return -1;
    }
    command->frequency_hz = get_u32(&p[1]);
    command->power_dbm = p[5];
    command->bandwidth_khz = get_u16(&p[6]);
    command->spreading_factor = p[8];
    command->coding_rate_num = p[9];
    command->coding_rate_den = p[10];
    command->sync_word = p[11];
    command->crc_on = p[12];
    break;
  default:
    break;
  }
  return 0;
}

int cansat_protocol_encode_ack(uint32_t seq,
                               uint8_t acked_cmd,
                               uint8_t result,
                               uint8_t state,
                               uint8_t flags,
                               const radio_t *radio,
                               uint32_t timestamp_ms,
                               uint8_t *out,
                               uint16_t out_size,
                               uint16_t *written)
{
  uint8_t p[CANSAT_PROTOCOL_ACK_PAYLOAD];

  if ((radio == NULL) || (out == NULL) || (written == NULL))
  {
    return -1;
  }
  memset(p, 0, sizeof(p));
  p[0] = acked_cmd;
  p[1] = result;
  p[2] = state;
  p[3] = flags;
  put_u32(&p[4], radio->frequency_hz);
  p[8] = radio->power_dbm;
  put_u16(&p[9], radio->bandwidth_khz);
  p[11] = radio->spreading_factor;
  p[12] = radio->coding_rate_num;
  p[13] = radio->coding_rate_den;
  p[14] = radio->sync_word;
  p[15] = radio->crc_on;
  put_u32(&p[16], timestamp_ms);

  return encode_packet(CANSAT_PROTOCOL_MSG_ACK,
                       seq,
                       p,
                       (uint8_t)CANSAT_PROTOCOL_ACK_PAYLOAD,
                       out,
                       out_size,
                       written);
}

int cansat_protocol_decode_ack(const uint8_t *data,
                               uint16_t len,
                               cansat_protocol_ack_t *ack)
{
  const uint8_t *p = NULL;
  uint8_t plen = 0U;

  if ((ack == NULL) ||
      (decode_packet(data, len, CANSAT_PROTOCOL_MSG_ACK, &p, &plen) != 0) ||
      (plen != CANSAT_PROTOCOL_ACK_PAYLOAD))
  {
    return -1;
  }
  memset(ack, 0, sizeof(*ack));
  ack->seq = get_u32(&data[4]);
  ack->acked_cmd = p[0];
  ack->result = p[1];
  ack->state = p[2];
  ack->flags = p[3];
  ack->radio.frequency_hz = get_u32(&p[4]);
  ack->radio.power_dbm = p[8];
  ack->radio.bandwidth_khz = get_u16(&p[9]);
  ack->radio.spreading_factor = p[11];
  ack->radio.coding_rate_num = p[12];
  ack->radio.coding_rate_den = p[13];
  ack->radio.sync_word = p[14];
  ack->radio.crc_on = p[15];
  ack->t_ms = get_u32(&p[16]);
  return 0;
}

int cansat_protocol_encode_debug(uint32_t seq,
                                 uint32_t timestamp_ms,
                                 uint16_t ok_mask,
                                 uint8_t *out,
                                 uint16_t out_size,
                                 uint16_t *written)
{
  uint8_t p[CANSAT_PROTOCOL_DEBUG_PAYLOAD];

  if ((out == NULL) || (written == NULL))
  {
    return -1;
  }
  memset(p, 0, sizeof(p));
  put_u32(&p[0], timestamp_ms);
  put_u16(&p[4], ok_mask);

  return encode_packet(CANSAT_PROTOCOL_MSG_DEBUG,
                       seq,
                       p,
                       (uint8_t)CANSAT_PROTOCOL_DEBUG_PAYLOAD,
                       out,
                       out_size,
                       written);
}

int cansat_protocol_decode_debug(const uint8_t *data,
                                 uint16_t len,
                                 cansat_protocol_debug_t *debug)
{
  const uint8_t *p = NULL;
  uint8_t plen = 0U;

  if ((debug == NULL) ||
      (decode_packet(data, len, CANSAT_PROTOCOL_MSG_DEBUG, &p, &plen) != 0) ||
      (plen != CANSAT_PROTOCOL_DEBUG_PAYLOAD))
  {
    return -1;
  }
  memset(debug, 0, sizeof(*debug));
  debug->seq = get_u32(&data[4]);
  debug->t_ms = get_u32(&p[0]);
  debug->ok_mask = get_u16(&p[4]);
  return 0;
}
