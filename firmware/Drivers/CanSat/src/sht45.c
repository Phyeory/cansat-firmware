#include "sht45.h"

#include <stddef.h>

#define SHT_CMD_SOFT_RESET    0x94U
#define SHT_CMD_TRIG_HIGH     0xFDU
#define SHT_T_SCALE           (175.0f / 65535.0f)
#define SHT_T_OFFSET          (-45.0f)
#define SHT_RH_SCALE          (125.0f / 65535.0f)
#define SHT_RH_OFFSET         (-6.0f)

static uint8_t crc8(const uint8_t *data, uint8_t len)
{
  uint8_t crc = 0xFFU;

  for (uint8_t i = 0U; i < len; i++)
  {
    crc ^= data[i];
    for (uint8_t bit = 0U; bit < 8U; bit++)
    {
      crc = (crc & 0x80U) ? (uint8_t)((crc << 1) ^ 0x31U) : (uint8_t)(crc << 1);
    }
  }

  return crc;
}

static int write_cmd(sht45_t *dev, uint8_t cmd)
{
  uint16_t address = (uint16_t)(dev->address_7bit << 1);

  return (HAL_I2C_Master_Transmit(dev->i2c, address, &cmd, 1U, 100U) == HAL_OK) ? 0 : -1;
}

int sht45_init(sht45_t *dev, I2C_HandleTypeDef *i2c)
{
  if ((dev == NULL) || (i2c == NULL))
  {
    return -1;
  }

  dev->i2c = i2c;
  dev->address_7bit = SHT45_I2C_ADDRESS_7BIT;

  if (write_cmd(dev, SHT_CMD_SOFT_RESET) != 0)
  {
    return -1;
  }

  HAL_Delay(2U);
  return 0;
}

int sht45_start(sht45_t *dev)
{
  if (dev == NULL)
  {
    return -1;
  }

  return write_cmd(dev, SHT_CMD_TRIG_HIGH);
}

int sht45_read(sht45_t *dev, sht45_data_t *data)
{
  uint8_t raw[6] = {0};
  uint16_t address = 0U;

  if ((dev == NULL) || (data == NULL))
  {
    return -1;
  }

  address = (uint16_t)(dev->address_7bit << 1);
  if (HAL_I2C_Master_Receive(dev->i2c, address, raw, 6U, 100U) != HAL_OK)
  {
    return -1;
  }

  if ((crc8(&raw[0], 2U) != raw[2]) || (crc8(&raw[3], 2U) != raw[5]))
  {
    return -1;
  }

  uint16_t raw_temp = (uint16_t)(((uint16_t)raw[0] << 8) | raw[1]);
  uint16_t raw_rh = (uint16_t)(((uint16_t)raw[3] << 8) | raw[4]);

  data->temp_c = SHT_T_OFFSET + SHT_T_SCALE * (float)raw_temp;
  float rh = SHT_RH_OFFSET + SHT_RH_SCALE * (float)raw_rh;
  if (rh < 0.0f)
  {
    rh = 0.0f;
  }
  if (rh > 100.0f)
  {
    rh = 100.0f;
  }
  data->rh_pct = rh;

  return 1;
}
