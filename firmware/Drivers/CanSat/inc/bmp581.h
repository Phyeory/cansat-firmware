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
int bmp581_read(bmp581_t *dev, bmp581_data_t *data);
