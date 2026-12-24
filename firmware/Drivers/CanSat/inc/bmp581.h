#pragma once

#include "stm32g4xx_hal.h"

typedef struct
{
  SPI_HandleTypeDef *spi;
  GPIO_TypeDef *cs_port;
  uint16_t cs_pin;
} bmp581_t;

typedef struct
{
  float temp_c;
  float pressure_hpa;
} bmp581_data_t;

int bmp581_init(bmp581_t *dev, SPI_HandleTypeDef *spi, GPIO_TypeDef *cs_port, uint16_t cs_pin);
/* Return 1 when a sample is read, 0 if no new sample is ready (where supported), or -1 on error. */
int bmp581_read(bmp581_t *dev, bmp581_data_t *data);
