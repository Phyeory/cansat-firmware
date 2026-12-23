#include "cansat_devices.h"

#include "main.h"

#include <stddef.h>

int cansat_devices_init(cansat_devices_t *devices,
                        I2C_HandleTypeDef *i2c1,
                        SPI_HandleTypeDef *spi1,
                        SPI_HandleTypeDef *spi3,
                        UART_HandleTypeDef *usart1)
{
  if ((devices == NULL) || (i2c1 == NULL) || (spi1 == NULL) || (spi3 == NULL) || (usart1 == NULL))
  {
    return -1;
  }

  int result = 0;

  result |= bme688_init(&devices->bme688, spi1, BME_nCS_GPIO_Port, BME_nCS_Pin);
  result |= bmp581_init(&devices->bmp581, spi1, BMP_nCS_GPIO_Port, BMP_nCS_Pin);
  result |= lsm6dsv_init(&devices->lsm6dsv, spi1, LSM_nCS_GPIO_Port, LSM_nCS_Pin);
  result |= mlx90395_init(&devices->mlx90395, spi1, MMC_nCS_GPIO_Port, MMC_nCS_Pin);
  result |= sht45_init(&devices->sht45, i2c1);
  result |= max_m10s_init(&devices->gnss, usart1, GPS_nRST_GPIO_Port, GPS_nRST_Pin);
  result |= sdcard_init(&devices->sdcard, spi3, SD_nCS_GPIO_Port, SD_nCS_Pin);

  return result;
}
