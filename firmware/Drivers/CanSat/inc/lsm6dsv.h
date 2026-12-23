#pragma once

#include "stm32g4xx_hal.h"

typedef struct
{
  SPI_HandleTypeDef *spi;
  GPIO_TypeDef *cs_port;
  uint16_t cs_pin;
} lsm6dsv_t;

typedef struct
{
  float acc_x;
  float acc_y;
  float acc_z;
  float gyr_x;
  float gyr_y;
  float gyr_z;
} lsm6dsv_data_t;

int lsm6dsv_init(lsm6dsv_t *dev, SPI_HandleTypeDef *spi, GPIO_TypeDef *cs_port, uint16_t cs_pin);
int lsm6dsv_read(lsm6dsv_t *dev, lsm6dsv_data_t *data);
