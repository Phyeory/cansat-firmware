#include "test_support.h"

#include <string.h>

fake_sensors_state_t fake_sensors;
cansat_devices_status_t fake_devices_init_status;
cansat_ground_reference_t fake_ground_calibration;
int fake_ground_cal_result;
uint8_t fake_sd_memory[FAKE_SD_SECTORS][512];
uint8_t fake_sd_written[FAKE_SD_SECTORS];
int fake_sd_write_result;
int fake_sd_read_result;
int fake_sd_read_flip_offset;
uint32_t fake_sd_write_count;

void fake_devices_reset(void)
{
  memset(&fake_sensors, 0, sizeof(fake_sensors));
  fake_sensors.bmp_result = 1;
  fake_sensors.bmp.temp_c = 21.5f;
  fake_sensors.bmp.pressure_hpa = 1013.25f;
  fake_sensors.bme_start_result = 0;
  fake_sensors.bme_result = 1;
  fake_sensors.bme.temp_c = 21.8f;
  fake_sensors.bme.pressure_hpa = 1013.0f;
  fake_sensors.bme.rh_pct = 45.0f;
  fake_sensors.bme.gas_resistance_ohm = 80000.0f;
  fake_sensors.bme.gas_valid = 1U;
  fake_sensors.bme.heat_stable = 1U;
  fake_sensors.lsm_result = 1;
  fake_sensors.lsm.acc_z = 9.81f;
  fake_sensors.mlx_result = 1;
  fake_sensors.mlx.mag_x_uT = 20.0f;
  fake_sensors.mlx.mag_y_uT = -10.0f;
  fake_sensors.mlx.mag_z_uT = 40.0f;
  fake_sensors.sht_start_result = 0;
  fake_sensors.sht_result = 1;
  fake_sensors.sht.temp_c = 21.2f;
  fake_sensors.sht.rh_pct = 47.0f;

  memset(&fake_devices_init_status, 0, sizeof(fake_devices_init_status));
  memset(&fake_ground_calibration, 0, sizeof(fake_ground_calibration));
  fake_ground_calibration.pressure_valid = 1U;
  fake_ground_calibration.gas_valid = 1U;
  fake_ground_calibration.altitude_valid = 1U;
  fake_ground_calibration.altitude_m = 100.0f;
  fake_ground_calibration.pressure_hpa = 1013.25f;
  fake_ground_calibration.temperature_c = 21.0f;
  fake_ground_calibration.humidity_pct = 45.0f;
  fake_ground_calibration.gas_resistance_ohm = 80000.0f;
  fake_ground_cal_result = 0;

  memset(fake_sd_memory, 0xFF, sizeof(fake_sd_memory));
  memset(fake_sd_written, 0, sizeof(fake_sd_written));
  fake_sd_write_result = 0;
  fake_sd_read_result = 0;
  fake_sd_read_flip_offset = -1;
  fake_sd_write_count = 0U;
}

int bmp581_read(bmp581_t *dev, bmp581_data_t *data)
{
  (void)dev;
  if ((data == NULL) || (fake_sensors.bmp_result < 0))
  {
    return -1;
  }
  if (fake_sensors.bmp_result == 0)
  {
    return 0;
  }
  *data = fake_sensors.bmp;
  return 1;
}

int bme688_start(bme688_t *dev)
{
  (void)dev;
  return fake_sensors.bme_start_result;
}

int bme688_read(bme688_t *dev, bme688_data_t *data)
{
  (void)dev;
  if ((data == NULL) || (fake_sensors.bme_result < 0))
  {
    return -1;
  }
  if (fake_sensors.bme_zero_reads > 0U)
  {
    fake_sensors.bme_zero_reads--;
    return 0;
  }
  if (fake_sensors.bme_result == 0)
  {
    return 0;
  }
  *data = fake_sensors.bme;
  return 1;
}

int bme688_configure(bme688_t *dev, uint8_t os_temp, uint8_t os_pres, uint8_t os_hum)
{
  (void)dev;
  fake_sensors.bme_configure_calls++;
  fake_sensors.bme_scan_os_temp = os_temp;
  fake_sensors.bme_scan_os_pres = os_pres;
  fake_sensors.bme_scan_os_hum = os_hum;
  return fake_sensors.bme_config_result;
}

int bme688_set_heater_step(bme688_t *dev, uint16_t temp_c, uint16_t dur_ms)
{
  (void)dev;
  fake_sensors.bme_heater_temp_c = temp_c;
  fake_sensors.bme_heater_dur_ms = dur_ms;
  return 0;
}

/* Measurement time plus heater time, as the real driver computes it. */
uint32_t bme688_forced_duration_ms(bme688_t *dev, uint16_t heater_dur_ms)
{
  (void)dev;
  return 43U + (uint32_t)heater_dur_ms;
}

int bme688_start_scan(bme688_t *dev,
                      uint8_t os_temp,
                      uint8_t os_pres,
                      uint8_t os_hum,
                      const uint16_t *temp_c,
                      const uint16_t *repeats,
                      uint8_t steps)
{
  (void)dev;
  fake_sensors.bme_scan_start_calls++;
  if ((fake_sensors.bme_scan_start_result != 0) || (temp_c == NULL) ||
      (repeats == NULL) || (steps == 0U) || (steps > BME688_HEATER_STEPS))
  {
    return -1;
  }
  fake_sensors.bme_scan_os_temp = os_temp;
  fake_sensors.bme_scan_os_pres = os_pres;
  fake_sensors.bme_scan_os_hum = os_hum;
  fake_sensors.bme_scan_steps = steps;
  for (uint8_t i = 0U; i < steps; i++)
  {
    fake_sensors.bme_scan_temp_c[i] = temp_c[i];
    fake_sensors.bme_scan_repeats[i] = repeats[i];
  }
  return 0;
}

int bme688_read_scan(bme688_t *dev, bme688_data_t *data, uint8_t max_samples)
{
  uint8_t count;

  (void)dev;
  if ((data == NULL) || (max_samples == 0U) || (fake_sensors.bme_scan_result < 0))
  {
    return -1;
  }
  count = (fake_sensors.bme_scan_ready < max_samples) ? fake_sensors.bme_scan_ready : max_samples;
  for (uint8_t i = 0U; i < count; i++)
  {
    data[i] = fake_sensors.bme_scan;
    /* Each waiting reading belongs to the next heater step. */
    data[i].heater_step = (uint8_t)(fake_sensors.bme_scan_step + i);
  }
  fake_sensors.bme_scan_ready = (uint8_t)(fake_sensors.bme_scan_ready - count);
  fake_sensors.bme_scan_count = (uint8_t)(fake_sensors.bme_scan_count + count);
  fake_sensors.bme_scan_step = (uint8_t)(fake_sensors.bme_scan_step + count);
  return (int)count;
}

int bme688_sleep(bme688_t *dev)
{
  (void)dev;
  fake_sensors.bme_sleep_calls++;
  return 0;
}

int lsm6dsv_read(lsm6dsv_t *dev, lsm6dsv_data_t *data)
{
  (void)dev;
  if ((data == NULL) || (fake_sensors.lsm_result < 0))
  {
    return -1;
  }
  if (fake_sensors.lsm_result == 0)
  {
    return 0;
  }
  *data = fake_sensors.lsm;
  return 1;
}

int mlx90395_read(mlx90395_t *dev, mlx90395_data_t *data)
{
  (void)dev;
  if ((data == NULL) || (fake_sensors.mlx_result < 0))
  {
    return -1;
  }
  if (fake_sensors.mlx_zero_reads > 0U)
  {
    fake_sensors.mlx_zero_reads--;
    return 0;
  }
  if (fake_sensors.mlx_result == 0)
  {
    return 0;
  }
  *data = fake_sensors.mlx;
  return 1;
}

int sht45_start(sht45_t *dev)
{
  (void)dev;
  return fake_sensors.sht_start_result;
}

int sht45_read(sht45_t *dev, sht45_data_t *data)
{
  (void)dev;
  if ((data == NULL) || (fake_sensors.sht_result < 0))
  {
    return -1;
  }
  if (fake_sensors.sht_result == 0)
  {
    return 0;
  }
  *data = fake_sensors.sht;
  return 1;
}

int sdcard_write_block(sdcard_t *dev, uint32_t lba, const uint8_t *data)
{
  (void)dev;
  if ((data == NULL) || (lba >= FAKE_SD_SECTORS) || (fake_sd_write_result != 0))
  {
    return -1;
  }
  memcpy(fake_sd_memory[lba], data, 512U);
  fake_sd_written[lba] = 1U;
  fake_sd_write_count++;
  return 0;
}

int sdcard_read_block(sdcard_t *dev, uint32_t lba, uint8_t *data)
{
  (void)dev;
  if ((data == NULL) || (lba >= FAKE_SD_SECTORS) ||
      (fake_sd_read_result != 0) || (fake_sd_written[lba] == 0U))
  {
    return -1;
  }
  memcpy(data, fake_sd_memory[lba], 512U);
  if ((fake_sd_read_flip_offset >= 0) && (fake_sd_read_flip_offset < 512))
  {
    data[fake_sd_read_flip_offset] ^= 0x01U;
  }
  return 0;
}

static GPIO_TypeDef fake_gpio_port;

int cansat_devices_init(cansat_devices_t *devices,
                        I2C_HandleTypeDef *i2c1,
                        SPI_HandleTypeDef *spi1,
                        SPI_HandleTypeDef *spi2,
                        SPI_HandleTypeDef *spi3,
                        UART_HandleTypeDef *usart1,
                        TIM_HandleTypeDef *tim2,
                        cansat_devices_status_t *status)
{
  (void)i2c1;
  (void)spi1;
  (void)spi3;
  (void)usart1;
  if ((devices == NULL) || (spi2 == NULL) || (tim2 == NULL) ||
      (status == NULL))
  {
    return -1;
  }

  *status = fake_devices_init_status;

  if (status->radio == 0)
  {
    if (radio_init(&devices->radio, spi2, &fake_gpio_port, 1U,
                   &fake_gpio_port, 2U, RADIO_DEFAULT_FREQUENCY_HZ,
                   RADIO_DEFAULT_POWER_DBM) != 0)
    {
      status->radio = -1;
    }
  }
  if (status->servo1 == 0)
  {
    status->servo1 = servo_init(&devices->servo1, tim2, TIM_CHANNEL_1,
                                &fake_gpio_port, 1U);
    if (status->servo1 == 0)
    {
      status->servo1 = servo_configure_positional(&devices->servo1,
                                                  SERVO_SG90_MIN_PULSE_US,
                                                  SERVO_SG90_MAX_PULSE_US,
                                                  SERVO_SG90_MAX_ANGLE_DEG);
    }
  }
  if (status->servo2 == 0)
  {
    status->servo2 = servo_init(&devices->servo2, tim2, TIM_CHANNEL_3,
                                &fake_gpio_port, 2U);
    if (status->servo2 == 0)
    {
      status->servo2 = servo_configure_positional(&devices->servo2,
                                                  SERVO_M0090_MIN_PULSE_US,
                                                  SERVO_M0090_MAX_PULSE_US,
                                                  SERVO_M0090_MAX_ANGLE_DEG);
    }
  }

  if (status->bme688 == 0)
  {
    status->bme688 = cansat_gas_init(&devices->gas, &devices->bme688);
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

int cansat_calibrate_ground(cansat_devices_t *devices,
                            cansat_ground_reference_t *reference)
{
  if ((devices == NULL) || (reference == NULL))
  {
    return -1;
  }
  *reference = fake_ground_calibration;
  return fake_ground_cal_result;
}
