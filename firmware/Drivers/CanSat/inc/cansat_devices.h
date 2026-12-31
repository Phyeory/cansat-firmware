#pragma once

#include "bmp581.h"
#include "bme688.h"
#include "cansat_gas.h"
#include "lsm6dsv.h"
#include "max_m10s.h"
#include "mlx90395.h"
#include "radio.h"
#include "sdcard.h"
#include "servo.h"
#include "sht45.h"
#include "usb_serial.h"

typedef struct
{
  bmp581_t bmp581;
  bme688_t bme688;
  cansat_gas_t gas; /* Gas sampling pipeline driving bme688. */
  lsm6dsv_t lsm6dsv;
  mlx90395_t mlx90395;
  sht45_t sht45;
  max_m10s_t gnss;
  sdcard_t sdcard;
  radio_t radio;
  usb_serial_t usb; /* USB CDC serial link to the ground station. */
  servo_t servo1; /* SG90 - parachute */
  servo_t servo2; /* M0090 - fins */
} cansat_devices_t;

typedef struct
{
  int bme688;
  int bmp581;
  int lsm6dsv;
  int mlx90395;
  int sht45;
  int gnss;
  int sdcard;
  int radio;
  int servo1;
  int servo2;
} cansat_devices_status_t;

int cansat_devices_init(cansat_devices_t *devices,
                        I2C_HandleTypeDef *i2c1,
                        SPI_HandleTypeDef *spi1,
                        SPI_HandleTypeDef *spi2,
                        SPI_HandleTypeDef *spi3,
                        UART_HandleTypeDef *usart1,
                        TIM_HandleTypeDef *tim2,
                        cansat_devices_status_t *status);
