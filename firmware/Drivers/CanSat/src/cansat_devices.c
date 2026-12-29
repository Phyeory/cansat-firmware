#include "cansat_devices.h"

#include "main.h"

#include <stddef.h>

int cansat_devices_init(cansat_devices_t *devices,
                        I2C_HandleTypeDef *i2c1,
                        SPI_HandleTypeDef *spi1,
                        SPI_HandleTypeDef *spi2,
                        SPI_HandleTypeDef *spi3,
                        UART_HandleTypeDef *usart1,
                        TIM_HandleTypeDef *tim2,
                        cansat_devices_status_t *status)
{
  if ((devices == NULL) || (i2c1 == NULL) || (spi1 == NULL) ||
      (spi2 == NULL) || (spi3 == NULL) || (usart1 == NULL) ||
      (tim2 == NULL) || (status == NULL))
  {
    return -1;
  }

  status->bme688 = bme688_init(&devices->bme688, spi1, BME_nCS_GPIO_Port, BME_nCS_Pin);
  if (status->bme688 == 0)
  {
    status->bme688 = cansat_gas_init(&devices->gas, &devices->bme688);
  }
  status->bmp581 = bmp581_init(&devices->bmp581, spi1, BMP_nCS_GPIO_Port, BMP_nCS_Pin);
  status->lsm6dsv = lsm6dsv_init(&devices->lsm6dsv, spi1, LSM_nCS_GPIO_Port, LSM_nCS_Pin);
  status->mlx90395 = mlx90395_init(&devices->mlx90395, spi1, MMC_nCS_GPIO_Port, MMC_nCS_Pin);
  status->sht45 = sht45_init(&devices->sht45, i2c1);
  status->gnss = max_m10s_init(&devices->gnss, usart1, GPS_nRST_GPIO_Port, GPS_nRST_Pin);
  status->sdcard = sdcard_init(&devices->sdcard, spi3, SD_nCS_GPIO_Port, SD_nCS_Pin);
  status->radio = radio_init(&devices->radio,
                             spi2,
                             RADIO_nCS_GPIO_Port,
                             RADIO_nCS_Pin,
                              RADIO_nRST_GPIO_Port,
                              RADIO_nRST_Pin,
                              RADIO_DEFAULT_FREQUENCY_HZ,
                              RADIO_DEFAULT_POWER_DBM);
  /* servo1: SG90 (parachute), servo2: M0090 (fins) */
  status->servo1 = servo_init(&devices->servo1,
                              tim2,
                              TIM_CHANNEL_1,
                              SERVO1_EN_GPIO_Port,
                              SERVO1_EN_Pin);
  status->servo2 = servo_init(&devices->servo2,
                              tim2,
                              TIM_CHANNEL_3,
                              SERVO2_EN_GPIO_Port,
                              SERVO2_EN_Pin);
  if (status->servo1 == 0)
  {
    status->servo1 = servo_configure_positional(&devices->servo1,
                                                SERVO_SG90_MIN_PULSE_US,
                                                SERVO_SG90_MAX_PULSE_US,
                                                SERVO_SG90_MAX_ANGLE_DEG);
  }
  if (status->servo2 == 0)
  {
    status->servo2 = servo_configure_positional(&devices->servo2,
                                                SERVO_M0090_MIN_PULSE_US,
                                                SERVO_M0090_MAX_PULSE_US,
                                                SERVO_M0090_MAX_ANGLE_DEG);
  }

  if ((status->bme688 != 0) || (status->bmp581 != 0) ||
      (status->lsm6dsv != 0) || (status->mlx90395 != 0) ||
      (status->sht45 != 0) || (status->gnss != 0) ||
      (status->sdcard != 0) || (status->radio != 0) ||
      (status->servo1 != 0) || (status->servo2 != 0))
  {
    return -1;
  }

  return 0;
}
