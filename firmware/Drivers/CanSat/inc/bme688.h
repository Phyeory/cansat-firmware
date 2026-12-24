#pragma once

#include "stm32g4xx_hal.h"
#include "bme68x.h"

typedef struct
{
  SPI_HandleTypeDef *spi;
  GPIO_TypeDef *cs_port;
  uint16_t cs_pin;
  struct bme68x_dev dev;
} bme688_t;

typedef struct
{
  float temp_c;
  float pressure_hpa;
  float rh_pct;
  float gas_resistance_ohm;
} bme688_data_t;

int bme688_init(bme688_t *dev, SPI_HandleTypeDef *spi, GPIO_TypeDef *cs_port, uint16_t cs_pin);
int bme688_start(bme688_t *dev);
/* Return 1 when a sample is read, 0 if no new sample is ready (where supported), or -1 on error. */
int bme688_read(bme688_t *dev, bme688_data_t *data);
