#include "lsm6dsv.h"

#include "cansat_spi.h"

#include <stddef.h>

#define LSM6DSV_REG_WHO_AM_I       0x0FU
#define LSM6DSV_WHO_AM_I_VALUE     0x70U
#define LSM6DSV_REG_CTRL1          0x10U
#define LSM6DSV_REG_CTRL2          0x11U
#define LSM6DSV_REG_CTRL3          0x12U
#define LSM6DSV_REG_CTRL6          0x15U
#define LSM6DSV_REG_CTRL8          0x17U
#define LSM6DSV_REG_OUT_GYRO       0x22U
#define LSM6DSV_SW_RESET           0x01U
#define LSM6DSV_BDU_IF_INC         0x44U
#define LSM6DSV_ODR_120HZ          0x06U
#define LSM6DSV_FS_2000DPS         0x04U
#define LSM6DSV_FS_8G              0x02U
#define LSM6DSV_ACC_LSB_PER_G      4096.0f
#define LSM6DSV_GYR_LSB_PER_DPS    14.285714f
#define LSM6DSV_GRAVITY_MPS2       9.80665f

static int read_regs(lsm6dsv_t *dev, uint8_t reg, uint8_t *data, uint16_t len)
{
  uint8_t tx[16] = {0};
  uint8_t rx[16] = {0};

  if ((dev == NULL) || (data == NULL) || (len == 0U) || (len > 15U))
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

static int write_reg(lsm6dsv_t *dev, uint8_t reg, uint8_t value)
{
  uint8_t tx[2] = {(uint8_t)(reg & 0x7FU), value};
  uint8_t rx[2] = {0};

  if (dev == NULL)
  {
    return -1;
  }

  return cansat_spi_transfer(dev->spi, dev->cs_port, dev->cs_pin, tx, rx, 2U);
}

int lsm6dsv_init(lsm6dsv_t *dev, SPI_HandleTypeDef *spi, GPIO_TypeDef *cs_port, uint16_t cs_pin)
{
  uint8_t who_am_i = 0U;

  if ((dev == NULL) || (spi == NULL) || (cs_port == NULL) || (cs_pin == 0U))
  {
    return -1;
  }

  dev->spi = spi;
  dev->cs_port = cs_port;
  dev->cs_pin = cs_pin;

  HAL_Delay(10U);
  if ((read_regs(dev, LSM6DSV_REG_WHO_AM_I, &who_am_i, 1U) != 0) ||
      (who_am_i != LSM6DSV_WHO_AM_I_VALUE))
  {
    return -2;
  }

  if (write_reg(dev, LSM6DSV_REG_CTRL3, LSM6DSV_SW_RESET) != 0)
  {
    return -3;
  }
  HAL_Delay(10U);

  if (write_reg(dev, LSM6DSV_REG_CTRL3, LSM6DSV_BDU_IF_INC) != 0)
  {
    return -4;
  }
  if (write_reg(dev, LSM6DSV_REG_CTRL8, LSM6DSV_FS_8G) != 0)
  {
    return -5;
  }
  if (write_reg(dev, LSM6DSV_REG_CTRL6, LSM6DSV_FS_2000DPS) != 0)
  {
    return -6;
  }
  if (write_reg(dev, LSM6DSV_REG_CTRL1, LSM6DSV_ODR_120HZ) != 0)
  {
    return -7;
  }
  if (write_reg(dev, LSM6DSV_REG_CTRL2, LSM6DSV_ODR_120HZ) != 0)
  {
    return -8;
  }

  return 0;
}

int lsm6dsv_read(lsm6dsv_t *dev, lsm6dsv_data_t *data)
{
  uint8_t raw[12] = {0};

  if ((dev == NULL) || (data == NULL))
  {
    return -1;
  }

  if (read_regs(dev, LSM6DSV_REG_OUT_GYRO, raw, 12U) != 0)
  {
    return -1;
  }

  int16_t gx = (int16_t)((uint16_t)raw[0] | ((uint16_t)raw[1] << 8));
  int16_t gy = (int16_t)((uint16_t)raw[2] | ((uint16_t)raw[3] << 8));
  int16_t gz = (int16_t)((uint16_t)raw[4] | ((uint16_t)raw[5] << 8));
  int16_t ax = (int16_t)((uint16_t)raw[6] | ((uint16_t)raw[7] << 8));
  int16_t ay = (int16_t)((uint16_t)raw[8] | ((uint16_t)raw[9] << 8));
  int16_t az = (int16_t)((uint16_t)raw[10] | ((uint16_t)raw[11] << 8));

  data->acc_x = (float)ax / LSM6DSV_ACC_LSB_PER_G * LSM6DSV_GRAVITY_MPS2;
  data->acc_y = (float)ay / LSM6DSV_ACC_LSB_PER_G * LSM6DSV_GRAVITY_MPS2;
  data->acc_z = (float)az / LSM6DSV_ACC_LSB_PER_G * LSM6DSV_GRAVITY_MPS2;
  data->gyr_x = (float)gx / LSM6DSV_GYR_LSB_PER_DPS;
  data->gyr_y = (float)gy / LSM6DSV_GYR_LSB_PER_DPS;
  data->gyr_z = (float)gz / LSM6DSV_GYR_LSB_PER_DPS;

  return 0;
}
