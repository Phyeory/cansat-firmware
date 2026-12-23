#pragma once

#include "stm32g4xx_hal.h"

#define SHT45_I2C_ADDRESS_7BIT 0x44U

typedef struct
{
  I2C_HandleTypeDef *i2c;
  uint16_t address_7bit;
} sht45_t;

typedef struct
{
  float temp_c;
  float rh_pct;
} sht45_data_t;

int sht45_init(sht45_t *dev, I2C_HandleTypeDef *i2c);
int sht45_start(sht45_t *dev);
int sht45_read(sht45_t *dev, sht45_data_t *data);
