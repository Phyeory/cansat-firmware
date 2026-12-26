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
  bme688_t *dev = (bme688_t *)intf_ptr;

  if (dev->poll_only == 0U)
  {
    HAL_Delay((period + 999U) / 1000U);
  }
}

static void fill_sample(const struct bme68x_data *raw, bme688_data_t *data)
{
#ifdef BME68X_USE_FPU
  /* The float compensation already returns degrees Celsius and percent. */
  data->temp_c = raw->temperature;
  data->rh_pct = raw->humidity;
#else
  /* The integer compensation returns hundredths of a degree and
   * thousandths of a percent. */
  data->temp_c = (float)raw->temperature / 100.0f;
  data->rh_pct = (float)raw->humidity / 1000.0f;
#endif
  data->pressure_hpa = raw->pressure / 100.0f;
  data->heater_step = raw->gas_index;
  data->gas_valid = ((raw->status & BME68X_GASM_VALID_MSK) != 0U) ? 1U : 0U;
  data->heat_stable = ((raw->status & BME68X_HEAT_STAB_MSK) != 0U) ? 1U : 0U;
  data->gas_resistance_ohm = (data->gas_valid != 0U) ? (float)raw->gas_resistance : 0.0f;
}

int bme688_init(bme688_t *dev, SPI_HandleTypeDef *spi, GPIO_TypeDef *cs_port, uint16_t cs_pin)
{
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
    return -1;
  }

  /* Defaults for forced mode: one 300 degC / 100 ms heater step. */
  if (bme688_configure(dev, BME68X_OS_2X, BME68X_OS_1X, BME68X_OS_16X) != 0)
  {
    return -1;
  }
  if (bme688_set_heater_step(dev, 300U, 100U) != 0)
  {
    return -1;
  }

  return 0;
}

int bme688_configure(bme688_t *dev, uint8_t os_temp, uint8_t os_pres, uint8_t os_hum)
{
  struct bme68x_conf conf = {0};

  if (dev == NULL)
  {
    return -1;
  }

  conf.filter = BME68X_FILTER_OFF;
  conf.odr = BME68X_ODR_NONE;
  conf.os_temp = os_temp;
  conf.os_pres = os_pres;
  conf.os_hum = os_hum;
  if (bme68x_set_conf(&conf, &dev->dev) != BME68X_OK)
  {
    return -1;
  }
  dev->conf = conf;

  return 0;
}

int bme688_set_heater_step(bme688_t *dev, uint16_t temp_c, uint16_t dur_ms)
{
  struct bme68x_heatr_conf heatr_conf = {0};

  if (dev == NULL)
  {
    return -1;
  }

  heatr_conf.enable = BME68X_ENABLE;
  heatr_conf.heatr_temp = temp_c;
  heatr_conf.heatr_dur = dur_ms;
  return (bme68x_set_heatr_conf(BME68X_FORCED_MODE, &heatr_conf, &dev->dev) == BME68X_OK) ? 0 : -1;
}

int bme688_start(bme688_t *dev)
{
  if (dev == NULL)
  {
    return -1;
  }

  return (bme68x_set_op_mode(BME68X_FORCED_MODE, &dev->dev) == BME68X_OK) ? 0 : -1;
}

/* The sensor clears a reading's new-data flag when that status register is
 * read, so the flag must not be looked at on its own: the Bosch API reads it
 * together with the data. While no new data is present the API retries for up
 * to 50 ms; poll_only makes those retries wait nothing, so this never blocks. */
int bme688_read(bme688_t *dev, bme688_data_t *data)
{
  struct bme68x_data raw = {0};
  uint8_t n_data = 0U;
  int8_t result;

  if ((dev == NULL) || (data == NULL))
  {
    return -1;
  }

  dev->poll_only = 1U;
  result = bme68x_get_data(BME68X_FORCED_MODE, &raw, &n_data, &dev->dev);
  dev->poll_only = 0U;
  if ((result != BME68X_OK) && (result != BME68X_W_NO_NEW_DATA))
  {
    return -1;
  }
  if (n_data == 0U)
  {
    return 0;
  }

  fill_sample(&raw, data);
  return 1;
}

uint32_t bme688_forced_duration_ms(bme688_t *dev, uint16_t heater_dur_ms)
{
  uint32_t meas_us;

  if (dev == NULL)
  {
    return 0U;
  }

  meas_us = bme68x_get_meas_dur(BME68X_FORCED_MODE, &dev->conf, &dev->dev);
  return (uint32_t)((meas_us + 999U) / 1000U) + (uint32_t)heater_dur_ms;
}

int bme688_start_scan(bme688_t *dev,
                      uint8_t os_temp,
                      uint8_t os_pres,
                      uint8_t os_hum,
                      const uint16_t *temp_c,
                      const uint16_t *repeats,
                      uint8_t steps)
{
  struct bme68x_heatr_conf heatr_conf = {0};
  uint16_t temps[BME688_HEATER_STEPS] = {0U};
  uint16_t counts[BME688_HEATER_STEPS] = {0U};
  uint32_t meas_ms;

  if ((dev == NULL) || (temp_c == NULL) || (repeats == NULL) ||
      (steps == 0U) || (steps > BME688_HEATER_STEPS))
  {
    return -1;
  }

  if (bme688_configure(dev, os_temp, os_pres, os_hum) != 0)
  {
    return -1;
  }

  for (uint8_t i = 0U; i < steps; i++)
  {
    /* The Bosch API writes each repeat count straight to the sensor's 8-bit
     * gas-wait register. */
    if (repeats[i] > 255U)
    {
      return -1;
    }
    temps[i] = temp_c[i];
    counts[i] = repeats[i];
  }

  /* One repeat takes the measurement time plus the shared heater wait, so the
   * wait is what is left of the time base. */
  meas_ms = bme68x_get_meas_dur(BME68X_PARALLEL_MODE, &dev->conf, &dev->dev) / 1000U;
  if (meas_ms >= BME688_SCAN_STEP_MS)
  {
    return -1;
  }

  heatr_conf.enable = BME68X_ENABLE;
  heatr_conf.heatr_temp_prof = temps;
  heatr_conf.heatr_dur_prof = counts;
  heatr_conf.profile_len = steps;
  heatr_conf.shared_heatr_dur = (uint16_t)(BME688_SCAN_STEP_MS - meas_ms);
  if (bme68x_set_heatr_conf(BME68X_PARALLEL_MODE, &heatr_conf, &dev->dev) != BME68X_OK)
  {
    return -1;
  }

  return (bme68x_set_op_mode(BME68X_PARALLEL_MODE, &dev->dev) == BME68X_OK) ? 0 : -1;
}

int bme688_read_scan(bme688_t *dev, bme688_data_t *data, uint8_t max_samples)
{
  struct bme68x_data raw[3] = {{0}};
  uint8_t n_data = 0U;
  uint8_t copied = 0U;
  int8_t result;

  if ((dev == NULL) || (data == NULL) || (max_samples == 0U))
  {
    return -1;
  }

  result = bme68x_get_data(BME68X_PARALLEL_MODE, raw, &n_data, &dev->dev);
  if ((result != BME68X_OK) && (result != BME68X_W_NO_NEW_DATA))
  {
    return -1;
  }
  if (n_data == 0U)
  {
    return 0;
  }

  /* The Bosch API sorts new readings to the front, oldest first. */
  for (uint8_t i = 0U; (i < 3U) && (copied < max_samples); i++)
  {
    if ((raw[i].status & BME68X_NEW_DATA_MSK) != 0U)
    {
      fill_sample(&raw[i], &data[copied]);
      copied++;
    }
  }

  return (int)copied;
}

int bme688_sleep(bme688_t *dev)
{
  if (dev == NULL)
  {
    return -1;
  }

  return (bme68x_set_op_mode(BME68X_SLEEP_MODE, &dev->dev) == BME68X_OK) ? 0 : -1;
}
