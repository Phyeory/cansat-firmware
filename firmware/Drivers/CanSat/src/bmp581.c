#include "bmp581.h"

#include "cansat_spi.h"

#include <stddef.h>

#define BMP581_REG_CHIP_ID         0x01U
#define BMP581_CHIP_ID             0x50U
#define BMP581_REG_DATA            0x1DU
#define BMP581_REG_OSR_CONFIG      0x36U
#define BMP581_REG_ODR_CONFIG      0x37U
#define BMP581_REG_CMD             0x7EU
#define BMP581_CMD_SOFT_RESET      0xB6U
#define BMP581_OSR_CONFIG_VALUE    0x61U
#define BMP581_ODR_CONFIG_VALUE    0xBDU

static int read_regs(bmp581_t *dev, uint8_t reg, uint8_t *data, uint16_t len)
{
  uint8_t tx[8] = {0};
  uint8_t rx[8] = {0};

  if ((dev == NULL) || (data == NULL) || (len == 0U) || (len > 7U))
  {
    return -1;
  }

  tx[0] = (uint8_t)(reg | 0x80U);
  if (cansat_spi_transfer(dev->spi, dev->cs_port, dev->cs_pin, tx, rx, (uint16_t)(len + 1U)) != 0)
  {
    return -1;
  }

  for (uint16_t i = 0U; i < len; i++)
  {
    data[i] = rx[i + 1U];
  }

  return 0;
}

static int write_reg(bmp581_t *dev, uint8_t reg, uint8_t value)
{
  uint8_t tx[2] = {(uint8_t)(reg & 0x7FU), value};
  uint8_t rx[2] = {0};

  if (dev == NULL)
  {
    return -1;
  }

  return cansat_spi_transfer(dev->spi, dev->cs_port, dev->cs_pin, tx, rx, 2U);
}

int bmp581_init(bmp581_t *dev, SPI_HandleTypeDef *spi, GPIO_TypeDef *cs_port, uint16_t cs_pin)
{
  uint8_t chip_id = 0U;

  if ((dev == NULL) || (spi == NULL) || (cs_port == NULL) || (cs_pin == 0U))
  {
    return -1;
  }

  dev->spi = spi;
  dev->cs_port = cs_port;
  dev->cs_pin = cs_pin;

  HAL_Delay(2U);
  if ((read_regs(dev, BMP581_REG_CHIP_ID, &chip_id, 1U) != 0) || (chip_id != BMP581_CHIP_ID))
  {
    return -2;
  }

  if (write_reg(dev, BMP581_REG_CMD, BMP581_CMD_SOFT_RESET) != 0)
  {
    return -3;
  }
  HAL_Delay(3U);

  if (write_reg(dev, BMP581_REG_OSR_CONFIG, BMP581_OSR_CONFIG_VALUE) != 0)
  {
    return -4;
  }
  if (write_reg(dev, BMP581_REG_ODR_CONFIG, BMP581_ODR_CONFIG_VALUE) != 0)
  {
    return -5;
  }

  return 0;
}

int bmp581_read(bmp581_t *dev, bmp581_data_t *data)
{
  uint8_t rx[6] = {0};

  if ((dev == NULL) || (data == NULL))
  {
    return -1;
  }

  if (read_regs(dev, BMP581_REG_DATA, rx, 6U) != 0)
  {
    return -1;
  }

  int32_t temp_raw = (int32_t)(((uint32_t)rx[2] << 16) |
                               ((uint32_t)rx[1] << 8) |
                               (uint32_t)rx[0]);
  if ((temp_raw & 0x800000) != 0)
  {
    temp_raw |= (int32_t)0xFF000000;
  }

  uint32_t press_raw = ((uint32_t)rx[5] << 16) |
                       ((uint32_t)rx[4] << 8) |
                       (uint32_t)rx[3];

  data->temp_c = (float)temp_raw / 65536.0f;
  data->pressure_hpa = ((float)press_raw / 64.0f) / 100.0f;

  return 0;
}
