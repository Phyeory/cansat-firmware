#include "mlx90395.h"

#include "cansat_spi.h"

#include <stddef.h>

#define MLX_CMD_EXIT_MODE     0x80U
#define MLX_CMD_RESET         0xF0U
#define MLX_CMD_SINGLE_XYZT   0x3FU
#define MLX_CMD_READ_XYZT     0x4FU
#define MLX_STATUS_DRDY       0x01U
#define MLX_STATUS_RESET      0x02U
#define MLX_STATUS_SMMODE     0x20U
#define MLX_UT_PER_LSB        0.714f

static uint8_t send_command(mlx90395_t *dev, uint8_t cmd)
{
  uint8_t tx[2] = {cmd, 0x00U};
  uint8_t rx[2] = {0U, 0xFFU};

  if (cansat_spi_transfer(dev->spi, dev->cs_port, dev->cs_pin, tx, rx, 2U) != 0)
  {
    return 0xFFU;
  }

  return rx[1];
}

int mlx90395_init(mlx90395_t *dev, SPI_HandleTypeDef *spi, GPIO_TypeDef *cs_port, uint16_t cs_pin)
{
  if ((dev == NULL) || (spi == NULL) || (cs_port == NULL) || (cs_pin == 0U))
  {
    return -1;
  }

  dev->spi = spi;
  dev->cs_port = cs_port;
  dev->cs_pin = cs_pin;

  (void)send_command(dev, MLX_CMD_EXIT_MODE);
  if (send_command(dev, MLX_CMD_EXIT_MODE) == 0xFFU)
  {
    return -1;
  }
  HAL_Delay(10U);

  {
    uint8_t tx[1] = {MLX_CMD_RESET};
    uint8_t rx[1] = {0U};
    if (cansat_spi_transfer(dev->spi, dev->cs_port, dev->cs_pin, tx, rx, 1U) != 0)
    {
      return -1;
    }
  }
  HAL_Delay(10U);
  (void)send_command(dev, MLX_CMD_EXIT_MODE);
  HAL_Delay(1U);

  return 0;
}

int mlx90395_read(mlx90395_t *dev, mlx90395_data_t *data)
{
  uint8_t tx[12] = {MLX_CMD_READ_XYZT};
  uint8_t rx[12] = {0};

  if ((dev == NULL) || (data == NULL))
  {
    return -1;
  }

  if (send_command(dev, MLX_CMD_SINGLE_XYZT) != MLX_STATUS_SMMODE)
  {
    return 0;
  }

  HAL_Delay(2U);

  if (cansat_spi_transfer(dev->spi, dev->cs_port, dev->cs_pin, tx, rx, 12U) != 0)
  {
    return -1;
  }
  if ((rx[1] & MLX_STATUS_DRDY) == 0U)
  {
    return 0;
  }

  int16_t x = (int16_t)(((uint16_t)rx[4] << 8) | rx[5]);
  int16_t y = (int16_t)(((uint16_t)rx[6] << 8) | rx[7]);
  int16_t z = (int16_t)(((uint16_t)rx[8] << 8) | rx[9]);

  data->mag_x_uT = (float)x * MLX_UT_PER_LSB;
  data->mag_y_uT = (float)y * MLX_UT_PER_LSB;
  data->mag_z_uT = (float)z * MLX_UT_PER_LSB;

  return 1;
}
