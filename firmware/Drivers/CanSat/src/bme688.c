#include "bme688.h"

#include "cansat_spi.h"

#include <stddef.h>
#include <string.h>

static int8_t bme_spi_read(uint8_t reg_addr, uint8_t *reg_data, uint32_t len, void *intf_ptr)
{
  bme688_t *dev = (bme688_t *)intf_ptr;
  uint8_t tx[64] = {0};
  uint8_t rx[64] = {0};

  if ((dev == NULL) || (reg_data == NULL) || (len == 0U) || (len > 63U))
  {
    return -1;
  }

  tx[0] = (uint8_t)(reg_addr | 0x80U);
  if (cansat_spi_transfer(dev->spi, dev->cs_port, dev->cs_pin, tx, rx, (uint16_t)(len + 1U)) != 0)
  {
    return -1;
  }

  memcpy(reg_data, &rx[1], len);
  return 0;
}

static int8_t bme_spi_write(uint8_t reg_addr, const uint8_t *reg_data, uint32_t len, void *intf_ptr)
{
  bme688_t *dev = (bme688_t *)intf_ptr;
  uint8_t tx[64] = {0};
  uint8_t rx[64] = {0};

  if ((dev == NULL) || (reg_data == NULL) || (len == 0U) || (len > 63U))
  {
    return -1;
  }

  tx[0] = (uint8_t)(reg_addr & 0x7FU);
  memcpy(&tx[1], reg_data, len);

  return (int8_t)cansat_spi_transfer(dev->spi, dev->cs_port, dev->cs_pin, tx, rx, (uint16_t)(len + 1U));
}

static void bme_delay_us(uint32_t period, void *intf_ptr)
{
  (void)intf_ptr;
  HAL_Delay((period + 999U) / 1000U);
}

int bme688_init(bme688_t *dev, SPI_HandleTypeDef *spi, GPIO_TypeDef *cs_port, uint16_t cs_pin)
{
  struct bme68x_conf conf = {0};
  struct bme68x_heatr_conf heatr_conf = {0};

  if ((dev == NULL) || (spi == NULL) || (cs_port == NULL) || (cs_pin == 0U))
  {
    return -1;
  }

  memset(dev, 0, sizeof(*dev));
  dev->spi = spi;
  dev->cs_port = cs_port;
  dev->cs_pin = cs_pin;

  dev->dev.intf = BME68X_SPI_INTF;
  dev->dev.intf_ptr = dev;
  dev->dev.read = bme_spi_read;
  dev->dev.write = bme_spi_write;
  dev->dev.delay_us = bme_delay_us;
  dev->dev.amb_temp = 25;

  if (bme68x_init(&dev->dev) != BME68X_OK)
  {
    return -2;
  }

  conf.filter = BME68X_FILTER_OFF;
  conf.odr = BME68X_ODR_NONE;
  conf.os_hum = BME68X_OS_16X;
  conf.os_pres = BME68X_OS_1X;
  conf.os_temp = BME68X_OS_2X;
  if (bme68x_set_conf(&conf, &dev->dev) != BME68X_OK)
  {
    return -3;
  }

  heatr_conf.enable = BME68X_ENABLE;
  heatr_conf.heatr_temp = 300U;
  heatr_conf.heatr_dur = 100U;
  if (bme68x_set_heatr_conf(BME68X_FORCED_MODE, &heatr_conf, &dev->dev) != BME68X_OK)
  {
    return -4;
  }

  return 0;
}

int bme688_start(bme688_t *dev)
{
  if (dev == NULL)
  {
    return -1;
  }

  return (bme68x_set_op_mode(BME68X_FORCED_MODE, &dev->dev) == BME68X_OK) ? 0 : -1;
}

int bme688_read(bme688_t *dev, bme688_data_t *data)
{
  struct bme68x_data raw = {0};
  uint8_t n_data = 0U;

  if ((dev == NULL) || (data == NULL))
  {
    return -1;
  }

  if (bme68x_get_data(BME68X_FORCED_MODE, &raw, &n_data, &dev->dev) != BME68X_OK)
  {
    return -1;
  }
  if (n_data == 0U)
  {
    return 0;
  }

  data->temp_c = (float)raw.temperature / 100.0f;
  data->pressure_hpa = (float)raw.pressure / 100.0f;
  data->rh_pct = (float)raw.humidity / 1000.0f;
  data->gas_resistance_ohm = (float)raw.gas_resistance;

  return 1;
}
