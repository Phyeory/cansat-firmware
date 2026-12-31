#include "test_support.h"
#include "tests.h"

#include "cansat_frame.h"
#include "cansat_protocol.h"

#include <string.h>

static int near(float a, float b, float tolerance)
{
  float d = a - b;
  if (d < 0.0f)
  {
    d = -d;
  }
  return d <= tolerance;
}

static int near_double(double a, double b, double tolerance)
{
  double d = a - b;
  if (d < 0.0)
  {
    d = -d;
  }
  return d <= tolerance;
}

int test_protocol_crc_and_telemetry(void)
{
  static const char vector[] = "123456789";
  TEST_ASSERT(cansat_protocol_crc16((const uint8_t *)vector, 9U) == 0x29B1U);
  TEST_ASSERT(cansat_protocol_crc16(NULL, 9U) == 0xFFFFU);

  cansat_frame_t frame;
  memset(&frame, 0, sizeof(frame));
  frame.t_ms = 123456U;
  frame.valid_mask = CANSAT_FRAME_BMP581_VALID |
                     CANSAT_FRAME_BME688_VALID |
                     CANSAT_FRAME_LSM6DSV_VALID |
                     CANSAT_FRAME_MLX90395_VALID |
                     CANSAT_FRAME_SHT45_VALID |
                     CANSAT_FRAME_GNSS_VALID;
  frame.bmp581.temp_c = 20.25f;
  frame.bmp581.pressure_hpa = 1013.25f;
  frame.bme688.temp_c = 21.8f;
  frame.bme688.pressure_hpa = 1009.5f;
  frame.bme688.rh_pct = 45.0f;
  frame.bme688.gas_resistance_ohm = 80000.0f;
  frame.bme688.gas_valid = 1U;
  frame.bme688.heater_step = 3U;
  frame.gas_heater_temp_c = 380U;
  frame.sht45.temp_c = 21.2f;
  frame.sht45.rh_pct = 47.0f;
  frame.imu.acc_x = 1.5f;
  frame.imu.acc_y = -0.5f;
  frame.imu.acc_z = 9.81f;
  frame.imu.gyr_x = 12.5f;
  frame.imu.gyr_y = -3.0f;
  frame.imu.gyr_z = 0.0f;
  frame.lat_deg = 51.5074;
  frame.lon_deg = -0.1278;
  frame.gps_alt_m = 120.5f;
  frame.sats = 9U;
  frame.mag.mag_x_uT = 20.0f;
  frame.mag.mag_y_uT = -10.0f;
  frame.mag.mag_z_uT = 40.0f;

  uint8_t packet[CANSAT_PROTOCOL_MAX_PACKET];
  uint16_t len = 0U;
  TEST_ASSERT(cansat_protocol_encode_telemetry(&frame,
                                               CANSAT_STATE_DESCENT,
                                               0U,
                                               42U,
                                               packet,
                                               sizeof(packet),
                                               &len) == 0);
  TEST_ASSERT(len == CANSAT_PROTOCOL_TELEMETRY_PACKET_LEN);
  TEST_ASSERT(len == 80U);
  TEST_ASSERT(packet[0] == 'C');
  TEST_ASSERT(packet[1] == 'S');
  TEST_ASSERT(packet[2] == 1U);
  TEST_ASSERT(packet[3] == CANSAT_PROTOCOL_MSG_TELEMETRY);
  TEST_ASSERT(packet[4] == 42U);

  cansat_protocol_telemetry_t decoded;
  TEST_ASSERT(cansat_protocol_decode_telemetry(packet, len, &decoded) == 0);
  TEST_ASSERT(decoded.seq == 42U);
  TEST_ASSERT(decoded.t_ms == 123456U);
  TEST_ASSERT(decoded.state == CANSAT_STATE_DESCENT);
  TEST_ASSERT((decoded.flags & CANSAT_PROTOCOL_FLAG_GAS_VALID) != 0U);
  TEST_ASSERT(decoded.valid_mask == frame.valid_mask);
  TEST_ASSERT(near(decoded.temp_c, 20.25f, 0.001f));
  TEST_ASSERT(near(decoded.pressure_hpa, 1013.25f, 0.001f));
  TEST_ASSERT(near(decoded.bme_temp_c, 21.8f, 0.001f));
  TEST_ASSERT(near(decoded.bme_pressure_hpa, 1009.5f, 0.001f));
  TEST_ASSERT(near(decoded.rh_pct, 45.0f, 0.001f));
  TEST_ASSERT(decoded.gas_resistance_ohm > 79999.0f &&
              decoded.gas_resistance_ohm < 80001.0f);
  TEST_ASSERT(near(decoded.sht_temp_c, 21.2f, 0.001f));
  TEST_ASSERT(near(decoded.sht_rh_pct, 47.0f, 0.001f));
  TEST_ASSERT(near(decoded.acc_x, 1.5f, 0.001f));
  TEST_ASSERT(near(decoded.acc_y, -0.5f, 0.001f));
  TEST_ASSERT(near(decoded.acc_z, 9.81f, 0.001f));
  TEST_ASSERT(near(decoded.gyr_x, 12.5f, 0.001f));
  TEST_ASSERT(near(decoded.gyr_y, -3.0f, 0.001f));
  TEST_ASSERT(near_double(decoded.lat_deg, 51.5074, 0.0000002));
  TEST_ASSERT(near_double(decoded.lon_deg, -0.1278, 0.0000002));
  TEST_ASSERT(near(decoded.gps_alt_m, 120.5f, 0.001f));
  TEST_ASSERT(decoded.sats == 9U);
  TEST_ASSERT(near(decoded.mag_x_uT, 20.0f, 0.001f));
  TEST_ASSERT(near(decoded.mag_y_uT, -10.0f, 0.001f));
  TEST_ASSERT(near(decoded.mag_z_uT, 40.0f, 0.001f));
  TEST_ASSERT(decoded.gas_heater_step == 3U);
  TEST_ASSERT(decoded.gas_heater_temp_c == 380U);

  /* Invalid gas reading clears the gas flag even if the caller set it. */
  frame.bme688.gas_valid = 0U;
  TEST_ASSERT(cansat_protocol_encode_telemetry(&frame,
                                               CANSAT_STATE_ASCENT,
                                               CANSAT_PROTOCOL_FLAG_GAS_VALID,
                                               43U,
                                               packet,
                                               sizeof(packet),
                                               &len) == 0);
  TEST_ASSERT(cansat_protocol_decode_telemetry(packet, len, &decoded) == 0);
  TEST_ASSERT((decoded.flags & CANSAT_PROTOCOL_FLAG_GAS_VALID) == 0U);
  TEST_ASSERT(decoded.gas_resistance_ohm == 0.0f);

  /* Corrupted CRC, truncated packet, wrong message type and invalid args. */
  packet[len - 1U] ^= 0x01U;
  TEST_ASSERT(cansat_protocol_decode_telemetry(packet, len, &decoded) == -1);
  TEST_ASSERT(cansat_protocol_decode_telemetry(packet, (uint16_t)(len - 1U),
                                               &decoded) == -1);
  TEST_ASSERT(cansat_protocol_decode_telemetry(NULL, len, &decoded) == -1);
  TEST_ASSERT(cansat_protocol_decode_telemetry(packet, len, NULL) == -1);
  TEST_ASSERT(cansat_protocol_encode_telemetry(NULL, 0U, 0U, 1U, packet,
                                               sizeof(packet), &len) == -1);
  TEST_ASSERT(cansat_protocol_encode_telemetry(&frame, 0U, 0U, 1U, packet,
                                               10U, &len) == -1);
  TEST_ASSERT(cansat_protocol_encode_command(NULL, packet, sizeof(packet),
                                             &len) == -1);
  return 0;
}

int test_protocol_commands_and_ack(void)
{
  uint8_t packet[CANSAT_PROTOCOL_MAX_PACKET];
  uint16_t len = 0U;
  cansat_protocol_command_t command;
  cansat_protocol_command_t decoded;

  memset(&command, 0, sizeof(command));
  command.seq = 7U;
  command.id = CANSAT_PROTOCOL_CMD_PING;
  TEST_ASSERT(cansat_protocol_encode_command(&command, packet,
                                             sizeof(packet), &len) == 0);
  TEST_ASSERT(len == 12U);
  TEST_ASSERT(cansat_protocol_decode_command(packet, len, &decoded) == 0);
  TEST_ASSERT(decoded.seq == 7U);
  TEST_ASSERT(decoded.id == CANSAT_PROTOCOL_CMD_PING);

  command.id = CANSAT_PROTOCOL_CMD_SET_ARMED;
  command.armed = 1U;
  TEST_ASSERT(cansat_protocol_encode_command(&command, packet,
                                             sizeof(packet), &len) == 0);
  TEST_ASSERT(cansat_protocol_decode_command(packet, len, &decoded) == 0);
  TEST_ASSERT(decoded.armed == 1U);

  command.id = CANSAT_PROTOCOL_CMD_DEPLOY_PARACHUTE;
  TEST_ASSERT(cansat_protocol_encode_command(&command, packet,
                                             sizeof(packet), &len) == 0);
  TEST_ASSERT(cansat_protocol_decode_command(packet, len, &decoded) == 0);
  TEST_ASSERT(decoded.id == CANSAT_PROTOCOL_CMD_DEPLOY_PARACHUTE);

  command.id = CANSAT_PROTOCOL_CMD_SET_RADIO;
  command.frequency_hz = 434000000U;
  command.power_dbm = 10U;
  command.bandwidth_khz = 250U;
  command.spreading_factor = 7U;
  command.coding_rate_num = 4U;
  command.coding_rate_den = 5U;
  command.sync_word = 0x12U;
  command.crc_on = 1U;
  TEST_ASSERT(cansat_protocol_encode_command(&command, packet,
                                             sizeof(packet), &len) == 0);
  TEST_ASSERT(len == 24U);
  TEST_ASSERT(cansat_protocol_decode_command(packet, len, &decoded) == 0);
  TEST_ASSERT(decoded.frequency_hz == 434000000U);
  TEST_ASSERT(decoded.power_dbm == 10U);
  TEST_ASSERT(decoded.bandwidth_khz == 250U);
  TEST_ASSERT(decoded.spreading_factor == 7U);
  TEST_ASSERT(decoded.coding_rate_num == 4U);
  TEST_ASSERT(decoded.coding_rate_den == 5U);
  TEST_ASSERT(decoded.sync_word == 0x12U);
  TEST_ASSERT(decoded.crc_on == 1U);
  TEST_ASSERT(cansat_protocol_decode_telemetry(packet, len, &(cansat_protocol_telemetry_t){0}) == -1);

  packet[len - 1U] ^= 0x80U;
  TEST_ASSERT(cansat_protocol_decode_command(packet, len, &decoded) == -1);

  radio_t radio;
  memset(&radio, 0, sizeof(radio));
  radio.frequency_hz = 434000000U;
  radio.power_dbm = 10U;
  radio.bandwidth_khz = 250U;
  radio.spreading_factor = 7U;
  radio.coding_rate_num = 4U;
  radio.coding_rate_den = 5U;
  radio.sync_word = 0x12U;
  radio.crc_on = 1U;
  uint8_t ack_packet[CANSAT_PROTOCOL_MAX_PACKET];
  TEST_ASSERT(cansat_protocol_encode_ack(9U,
                                         CANSAT_PROTOCOL_CMD_PING,
                                         CANSAT_PROTOCOL_RESULT_OK,
                                         CANSAT_STATE_ASCENT,
                                         CANSAT_PROTOCOL_FLAG_ARMED,
                                         &radio,
                                         1234U,
                                         ack_packet,
                                         sizeof(ack_packet),
                                         &len) == 0);
  TEST_ASSERT(len == CANSAT_PROTOCOL_ACK_PACKET_LEN);
  cansat_protocol_ack_t ack;
  TEST_ASSERT(cansat_protocol_decode_ack(ack_packet, len, &ack) == 0);
  TEST_ASSERT(ack.seq == 9U);
  TEST_ASSERT(ack.acked_cmd == CANSAT_PROTOCOL_CMD_PING);
  TEST_ASSERT(ack.result == CANSAT_PROTOCOL_RESULT_OK);
  TEST_ASSERT(ack.state == CANSAT_STATE_ASCENT);
  TEST_ASSERT(ack.flags == CANSAT_PROTOCOL_FLAG_ARMED);
  TEST_ASSERT(ack.radio.frequency_hz == 434000000U);
  TEST_ASSERT(ack.radio.power_dbm == 10U);
  TEST_ASSERT(ack.radio.bandwidth_khz == 250U);
  TEST_ASSERT(ack.radio.spreading_factor == 7U);
  TEST_ASSERT(ack.radio.coding_rate_num == 4U);
  TEST_ASSERT(ack.radio.coding_rate_den == 5U);
  TEST_ASSERT(ack.radio.sync_word == 0x12U);
  TEST_ASSERT(ack.radio.crc_on == 1U);
  TEST_ASSERT(ack.t_ms == 1234U);
  TEST_ASSERT(cansat_protocol_encode_ack(9U, 1U, 0U, 0U, 0U, NULL, 0U,
                                         ack_packet, sizeof(ack_packet),
                                         &len) == -1);
  TEST_ASSERT(cansat_protocol_decode_ack(ack_packet, len, NULL) == -1);

  /* DEBUG command is a one-byte command like PING. */
  command.seq = 11U;
  command.id = CANSAT_PROTOCOL_CMD_DEBUG;
  TEST_ASSERT(cansat_protocol_encode_command(&command, packet,
                                             sizeof(packet), &len) == 0);
  TEST_ASSERT(len == 12U);
  TEST_ASSERT(cansat_protocol_decode_command(packet, len, &decoded) == 0);
  TEST_ASSERT(decoded.id == CANSAT_PROTOCOL_CMD_DEBUG);

  /* Debug result packet: t_ms plus one OK bit per hardware device. */
  uint8_t debug_packet[CANSAT_PROTOCOL_MAX_PACKET];
  TEST_ASSERT(cansat_protocol_encode_debug(11U, 4321U, 0x0155U,
                                           debug_packet,
                                           sizeof(debug_packet), &len) == 0);
  TEST_ASSERT(len == CANSAT_PROTOCOL_DEBUG_PACKET_LEN);
  TEST_ASSERT(len == 17U);
  TEST_ASSERT(debug_packet[3] == CANSAT_PROTOCOL_MSG_DEBUG);
  cansat_protocol_debug_t decoded_debug;
  TEST_ASSERT(cansat_protocol_decode_debug(debug_packet, len,
                                           &decoded_debug) == 0);
  TEST_ASSERT(decoded_debug.seq == 11U);
  TEST_ASSERT(decoded_debug.t_ms == 4321U);
  TEST_ASSERT(decoded_debug.ok_mask == 0x0155U);
  TEST_ASSERT(cansat_protocol_encode_debug(11U, 4321U, 0x0155U,
                                           NULL, sizeof(debug_packet),
                                           &len) == -1);
  TEST_ASSERT(cansat_protocol_decode_debug(debug_packet, len, NULL) == -1);
  debug_packet[len - 1U] ^= 0x01U;
  TEST_ASSERT(cansat_protocol_decode_debug(debug_packet, len,
                                           &decoded_debug) == -1);
  return 0;
}
