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

typedef struct
{
  SPI_HandleTypeDef *spi;
  GPIO_TypeDef *cs_port;
  uint16_t cs_pin;
  GPIO_TypeDef *reset_port;
  uint16_t reset_pin;
  uint32_t frequency_hz;
  uint8_t power_dbm;
} radio_t;

int radio_init(radio_t *dev,
               SPI_HandleTypeDef *spi,
               GPIO_TypeDef *cs_port,
               uint16_t cs_pin,
               GPIO_TypeDef *reset_port,
               uint16_t reset_pin,
               uint32_t frequency_hz,
               uint8_t power_dbm);
int radio_send(radio_t *dev, const uint8_t *data, uint16_t len);
/* Verify the radio is present and configured with the link settings above. */
int radio_check_config(radio_t *dev);
