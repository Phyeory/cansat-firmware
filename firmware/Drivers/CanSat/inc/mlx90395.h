#pragma once

#include "stm32g4xx_hal.h"

typedef struct
{
  SPI_HandleTypeDef *spi;
  GPIO_TypeDef *cs_port;
  uint16_t cs_pin;
} mlx90395_t;

typedef struct
{
  float mag_x_uT;
  float mag_y_uT;
  float mag_z_uT;
} mlx90395_data_t;

int mlx90395_init(mlx90395_t *dev, SPI_HandleTypeDef *spi, GPIO_TypeDef *cs_port, uint16_t cs_pin);
/* Return 1 when a sample is read, 0 if no new sample is ready (where supported), or -1 on error. */
int mlx90395_read(mlx90395_t *dev, mlx90395_data_t *data);
