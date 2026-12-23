#pragma once

#include "stm32g4xx_hal.h"

#include <stdint.h>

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
