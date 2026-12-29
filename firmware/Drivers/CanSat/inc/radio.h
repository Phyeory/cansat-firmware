#pragma once

#include "stm32g4xx_hal.h"

#include <stdint.h>

/* Link settings shared by the firmware and ground station. */
#define RADIO_DEFAULT_FREQUENCY_HZ 434000000U
#define RADIO_DEFAULT_POWER_DBM    10U
#define RADIO_BANDWIDTH_KHZ        250U
#define RADIO_SPREADING_FACTOR     7U
#define RADIO_CODING_RATE_NUM      4U
#define RADIO_CODING_RATE_DEN      5U
#define RADIO_CRC_ENABLED          1U
#define RADIO_SYNC_WORD_VALUE      0x12U
#define RADIO_MODEM_CONFIG_1_VALUE 0x82U
#define RADIO_MODEM_CONFIG_2_VALUE 0x74U
#define RADIO_MODEM_CONFIG_3_VALUE 0x04U

/* UK 433 MHz ISM allocation (Ofcom IR 2030): 10 dBm ERP with a <=10% duty
 * cycle, or 1 dBm for continuous operation. */
#define RADIO_UK_MIN_FREQUENCY_HZ  433050000U
#define RADIO_UK_MAX_FREQUENCY_HZ  434790000U
#define RADIO_UK_MAX_POWER_DBM     10U
#define RADIO_UK_LOW_POWER_DBM     1U
#define RADIO_UK_MAX_DUTY_PERCENT  10U
#define RADIO_UK_TELEMETRY_PAYLOAD 80U

typedef struct
{
  uint32_t frequency_hz;
  uint8_t power_dbm;
  uint16_t bandwidth_khz;
  uint8_t spreading_factor;
  uint8_t coding_rate_num;
  uint8_t coding_rate_den;
  uint8_t sync_word;
  uint8_t crc_on;
} radio_settings_t;

typedef struct
{
  SPI_HandleTypeDef *spi;
  GPIO_TypeDef *cs_port;
  uint16_t cs_pin;
  GPIO_TypeDef *reset_port;
  uint16_t reset_pin;
  uint32_t frequency_hz;
  uint8_t power_dbm;
  uint16_t bandwidth_khz;
  uint8_t spreading_factor;
  uint8_t coding_rate_num;
  uint8_t coding_rate_den;
  uint8_t sync_word;
  uint8_t crc_on;
} radio_t;

void radio_default_settings(radio_settings_t *settings);
int radio_settings_supported(const radio_settings_t *settings);
int radio_settings_uk_legal(const radio_settings_t *settings);
float radio_airtime_ms(uint16_t payload_len, const radio_settings_t *settings);

int radio_init(radio_t *dev,
               SPI_HandleTypeDef *spi,
               GPIO_TypeDef *cs_port,
               uint16_t cs_pin,
               GPIO_TypeDef *reset_port,
               uint16_t reset_pin,
               uint32_t frequency_hz,
               uint8_t power_dbm);
int radio_set_settings(radio_t *dev, const radio_settings_t *settings);
int radio_get_settings(const radio_t *dev, radio_settings_t *settings);
int radio_start_receive(radio_t *dev);
/* Non-blocking receive: 1 packet received, 0 nothing pending, -1 error. */
int radio_receive(radio_t *dev,
                  uint8_t *data,
                  uint16_t max_len,
                  uint16_t *len);
int radio_send(radio_t *dev, const uint8_t *data, uint16_t len);
/* Verify the radio is present and configured with its stored link settings. */
int radio_check_config(radio_t *dev);
