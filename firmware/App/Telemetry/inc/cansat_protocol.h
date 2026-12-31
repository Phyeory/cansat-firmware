#pragma once

#include "cansat_frame.h"
#include "cansat_state.h"
#include "radio.h"

#include <stdint.h>

/* Binary LoRa link protocol shared by the CanSat firmware and the ground
 * station. Multibyte fields are little-endian. Every packet ends with a
 * CRC-16/CCITT-FALSE over the header and payload. */
#define CANSAT_PROTOCOL_MAGIC_0              0x43U
#define CANSAT_PROTOCOL_MAGIC_1              0x53U
#define CANSAT_PROTOCOL_VERSION              0x01U
#define CANSAT_PROTOCOL_HEADER_SIZE          9U
#define CANSAT_PROTOCOL_CRC_SIZE             2U
#define CANSAT_PROTOCOL_MAX_PACKET           255U
#define CANSAT_PROTOCOL_TELEMETRY_PAYLOAD    69U
#define CANSAT_PROTOCOL_ACK_PAYLOAD          20U
#define CANSAT_PROTOCOL_COMMAND_MAX_PAYLOAD  13U
#define CANSAT_PROTOCOL_DEBUG_PAYLOAD        6U

#define CANSAT_PROTOCOL_TELEMETRY_PACKET_LEN \
  (CANSAT_PROTOCOL_HEADER_SIZE + CANSAT_PROTOCOL_TELEMETRY_PAYLOAD + CANSAT_PROTOCOL_CRC_SIZE)
#define CANSAT_PROTOCOL_ACK_PACKET_LEN \
  (CANSAT_PROTOCOL_HEADER_SIZE + CANSAT_PROTOCOL_ACK_PAYLOAD + CANSAT_PROTOCOL_CRC_SIZE)
#define CANSAT_PROTOCOL_DEBUG_PACKET_LEN \
  (CANSAT_PROTOCOL_HEADER_SIZE + CANSAT_PROTOCOL_DEBUG_PAYLOAD + CANSAT_PROTOCOL_CRC_SIZE)

typedef enum
{
  CANSAT_PROTOCOL_MSG_TELEMETRY = 1U,
  CANSAT_PROTOCOL_MSG_COMMAND = 2U,
  CANSAT_PROTOCOL_MSG_ACK = 3U,
  CANSAT_PROTOCOL_MSG_DEBUG = 4U
} cansat_protocol_msg_type_t;

typedef enum
{
  CANSAT_PROTOCOL_CMD_PING = 1U,
  CANSAT_PROTOCOL_CMD_SET_ARMED = 2U,
  CANSAT_PROTOCOL_CMD_DEPLOY_PARACHUTE = 3U,
  CANSAT_PROTOCOL_CMD_DEPLOY_FINS = 4U,
  CANSAT_PROTOCOL_CMD_SET_RADIO = 5U,
  CANSAT_PROTOCOL_CMD_DEBUG = 6U
} cansat_protocol_command_id_t;

typedef enum
{
  CANSAT_PROTOCOL_RESULT_OK = 0U,
  CANSAT_PROTOCOL_RESULT_FAILED = 1U,
  CANSAT_PROTOCOL_RESULT_INVALID = 2U,
  CANSAT_PROTOCOL_RESULT_UNARMED = 3U,
  CANSAT_PROTOCOL_RESULT_REJECTED = 4U
} cansat_protocol_result_t;

#define CANSAT_PROTOCOL_FLAG_ARMED              (1U << 0)
#define CANSAT_PROTOCOL_FLAG_PARACHUTE_DEPLOYED (1U << 1)
#define CANSAT_PROTOCOL_FLAG_FINS_DEPLOYED      (1U << 2)
#define CANSAT_PROTOCOL_FLAG_GAS_VALID          (1U << 3)

typedef struct
{
  uint32_t seq;
  uint8_t id;
  uint8_t armed;
  uint32_t frequency_hz;
  uint8_t power_dbm;
  uint16_t bandwidth_khz;
  uint8_t spreading_factor;
  uint8_t coding_rate_num;
  uint8_t coding_rate_den;
  uint8_t sync_word;
  uint8_t crc_on;
} cansat_protocol_command_t;

typedef struct
{
  uint32_t seq;
  uint8_t acked_cmd;
  uint8_t result;
  uint8_t state;
  uint8_t flags;
  radio_settings_t radio;
  uint32_t t_ms;
} cansat_protocol_ack_t;

typedef struct
{
  uint32_t seq;
  uint32_t t_ms;
  uint8_t state;
  uint8_t flags;
  uint8_t valid_mask;
  float temp_c;
  float pressure_hpa;
  float bme_temp_c;
  float bme_pressure_hpa;
  float rh_pct;
  float gas_resistance_ohm;
  float sht_temp_c;
  float sht_rh_pct;
  float acc_x;
  float acc_y;
  float acc_z;
  float gyr_x;
  float gyr_y;
  float gyr_z;
  double lat_deg;
  double lon_deg;
  float gps_alt_m;
  uint8_t sats;
  float mag_x_uT;
  float mag_y_uT;
  float mag_z_uT;
  uint8_t gas_heater_step;
  uint16_t gas_heater_temp_c;
} cansat_protocol_telemetry_t;

typedef struct
{
  uint32_t seq;
  uint32_t t_ms;
  uint16_t ok_mask;
} cansat_protocol_debug_t;

uint16_t cansat_protocol_crc16(const uint8_t *data, uint16_t len);

int cansat_protocol_encode_telemetry(const cansat_frame_t *frame,
                                     uint8_t state,
                                     uint8_t flags,
                                     uint32_t seq,
                                     uint8_t *out,
                                     uint16_t out_size,
                                     uint16_t *written);
int cansat_protocol_decode_telemetry(const uint8_t *data,
                                     uint16_t len,
                                     cansat_protocol_telemetry_t *telemetry);

int cansat_protocol_encode_command(const cansat_protocol_command_t *command,
                                   uint8_t *out,
                                   uint16_t out_size,
                                   uint16_t *written);
int cansat_protocol_decode_command(const uint8_t *data,
                                   uint16_t len,
                                   cansat_protocol_command_t *command);

int cansat_protocol_encode_ack(uint32_t seq,
                               uint8_t acked_cmd,
                               uint8_t result,
                               uint8_t state,
                               uint8_t flags,
                               const radio_t *radio,
                               uint32_t timestamp_ms,
                               uint8_t *out,
                               uint16_t out_size,
                               uint16_t *written);
int cansat_protocol_decode_ack(const uint8_t *data,
                               uint16_t len,
                               cansat_protocol_ack_t *ack);
int cansat_protocol_encode_debug(uint32_t seq,
                                 uint32_t timestamp_ms,
                                 uint16_t ok_mask,
                                 uint8_t *out,
                                 uint16_t out_size,
                                 uint16_t *written);
int cansat_protocol_decode_debug(const uint8_t *data,
                                 uint16_t len,
                                 cansat_protocol_debug_t *debug);
