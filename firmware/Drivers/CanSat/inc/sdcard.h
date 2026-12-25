#pragma once

#include "stm32g4xx_hal.h"

typedef struct
{
  SPI_HandleTypeDef *spi;
  GPIO_TypeDef *cs_port;
  uint16_t cs_pin;
} sdcard_t;

int sdcard_init(sdcard_t *dev, SPI_HandleTypeDef *spi, GPIO_TypeDef *cs_port, uint16_t cs_pin);
int sdcard_write_block(sdcard_t *dev, uint32_t lba, const uint8_t *data);
int sdcard_read_block(sdcard_t *dev, uint32_t lba, uint8_t *data);
