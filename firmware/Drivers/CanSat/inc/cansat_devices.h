#pragma once

#include "bmp581.h"
#include "bme688.h"
#include "lsm6dsv.h"
#include "max_m10s.h"
#include "mlx90395.h"
#include "sdcard.h"
#include "sht45.h"

typedef struct
{
  bmp581_t bmp581;
  bme688_t bme688;
  lsm6dsv_t lsm6dsv;
  mlx90395_t mlx90395;
  sht45_t sht45;
  max_m10s_t gnss;
  sdcard_t sdcard;
} cansat_devices_t;

int cansat_devices_init(cansat_devices_t *devices,
                        I2C_HandleTypeDef *i2c1,
                        SPI_HandleTypeDef *spi1,
                        SPI_HandleTypeDef *spi3,
                        UART_HandleTypeDef *usart1);
