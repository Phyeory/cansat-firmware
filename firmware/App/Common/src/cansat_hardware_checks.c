#include "cansat_hardware_checks.h"

#include "cansat_config.h"
#include "max_m10s.h"
#include "radio.h"
#include "servo.h"

#include <stddef.h>
#include <string.h>

static int in_range(float value, float minimum, float maximum)
{
  return ((value >= minimum) && (value <= maximum)) ? 1 : 0;
}

int cansat_check_bmp581(bmp581_t *dev)
{
  bmp581_data_t data;

  if ((dev == NULL) || (bmp581_read(dev, &data) != 1))
  {
    return -1;
  }

  return ((in_range(data.temp_c, -60.0f, 100.0f) != 0) &&
          (in_range(data.pressure_hpa, 100.0f, 1200.0f) != 0)) ? 0 : -1;
}

int cansat_check_bme688(bme688_t *dev)
{
  bme688_data_t data;

  if ((dev == NULL) || (bme688_start(dev) != 0))
  {
    return -1;
  }

  int read_result = 0;
  for (uint8_t attempt = 0U; attempt < 10U; attempt++)
  {
    HAL_Delay(20U);
    read_result = bme688_read(dev, &data);
    if (read_result == 1)
    {
      break;
    }
    if (read_result < 0)
    {
      return -1;
    }
  }
  if (read_result != 1)
  {
    return -1;
  }

  return ((in_range(data.temp_c, -40.0f, 85.0f) != 0) &&
          (in_range(data.pressure_hpa, 100.0f, 1200.0f) != 0) &&
          (in_range(data.rh_pct, 0.0f, 100.0f) != 0) &&
          (in_range(data.gas_resistance_ohm, 1.0f, 100000000.0f) != 0)) ? 0 : -1;
}

int cansat_check_lsm6dsv(lsm6dsv_t *dev)
{
  lsm6dsv_data_t data;

  if ((dev == NULL) || (lsm6dsv_read(dev, &data) != 1))
  {
    return -1;
  }

  return ((in_range(data.acc_x, -160.0f, 160.0f) != 0) &&
          (in_range(data.acc_y, -160.0f, 160.0f) != 0) &&
          (in_range(data.acc_z, -160.0f, 160.0f) != 0) &&
          (in_range(data.gyr_x, -2000.0f, 2000.0f) != 0) &&
          (in_range(data.gyr_y, -2000.0f, 2000.0f) != 0) &&
          (in_range(data.gyr_z, -2000.0f, 2000.0f) != 0)) ? 0 : -1;
}

int cansat_check_mlx90395(mlx90395_t *dev)
{
  mlx90395_data_t data;

  if (dev == NULL)
  {
    return -1;
  }

  int read_result = 0;
  for (uint8_t attempt = 0U; attempt < 5U; attempt++)
  {
    read_result = mlx90395_read(dev, &data);
    if (read_result == 1)
    {
      break;
    }
    if (read_result < 0)
    {
      return -1;
    }
    HAL_Delay(5U);
  }
  if (read_result != 1)
  {
    return -1;
  }

  return ((in_range(data.mag_x_uT, -5000.0f, 5000.0f) != 0) &&
          (in_range(data.mag_y_uT, -5000.0f, 5000.0f) != 0) &&
          (in_range(data.mag_z_uT, -5000.0f, 5000.0f) != 0)) ? 0 : -1;
}

int cansat_check_sht45(sht45_t *dev)
{
  sht45_data_t data;

  if ((dev == NULL) || (sht45_start(dev) != 0))
  {
    return -1;
  }
  HAL_Delay(20U);
  if (sht45_read(dev, &data) != 1)
  {
    return -1;
  }

  return ((in_range(data.temp_c, -60.0f, 125.0f) != 0) &&
          (in_range(data.rh_pct, 0.0f, 100.0f) != 0)) ? 0 : -1;
}

int cansat_check_sensor_readings(cansat_devices_t *devices,
                                 cansat_hardware_check_t *result)
{
  if ((devices == NULL) || (result == NULL))
  {
    return -1;
  }

  result->bmp581_ok = (cansat_check_bmp581(&devices->bmp581) == 0) ? 1U : 0U;
  result->bme688_ok = (cansat_check_bme688(&devices->bme688) == 0) ? 1U : 0U;
  result->lsm6dsv_ok = (cansat_check_lsm6dsv(&devices->lsm6dsv) == 0) ? 1U : 0U;
  result->mlx90395_ok = (cansat_check_mlx90395(&devices->mlx90395) == 0) ? 1U : 0U;
  result->sht45_ok = (cansat_check_sht45(&devices->sht45) == 0) ? 1U : 0U;
  result->sensors_ok = ((result->bmp581_ok != 0U) &&
                        (result->bme688_ok != 0U) &&
                        (result->lsm6dsv_ok != 0U) &&
                        (result->mlx90395_ok != 0U) &&
                        (result->sht45_ok != 0U)) ? 1U : 0U;

  return (result->sensors_ok != 0U) ? 0 : -1;
}

int cansat_check_gnss(max_m10s_t *gnss, uint32_t now_ms)
{
  if (gnss == NULL)
  {
    return -1;
  }

  (void)max_m10s_poll(gnss);
  return ((gnss->fix != 0U) &&
          (max_m10s_is_fresh(gnss, now_ms, MAX_M10S_FIX_TIMEOUT_MS) != 0U)) ?
         0 : -1;
}

int cansat_check_sd_readback(sdcard_t *sd, uint32_t lba)
{
  uint8_t written[CANSAT_SD_BLOCK_SIZE];
  uint8_t readback[CANSAT_SD_BLOCK_SIZE];

  if (sd == NULL)
  {
    return -1;
  }

  for (uint16_t i = 0U; i < CANSAT_SD_BLOCK_SIZE; i++)
  {
    written[i] = (uint8_t)((i * 31U + 0x5AU) & 0xFFU);
  }
  memset(readback, 0, sizeof(readback));

  if (sdcard_write_block(sd, lba, written) != 0)
  {
    return -1;
  }
  if (sdcard_read_block(sd, lba, readback) != 0)
  {
    return -1;
  }

  return (memcmp(written, readback, sizeof(written)) == 0) ? 0 : -1;
}

int cansat_check_radio(radio_t *radio)
{
  radio_settings_t settings;

  if ((radio == NULL) || (radio_get_settings(radio, &settings) != 0) ||
      (radio_settings_uk_legal(&settings) == 0))
  {
    return -1;
  }

  return radio_check_config(radio);
}

int cansat_check_servo_travel(servo_t *servo)
{
  if ((servo == NULL) || (servo->tim == NULL) ||
      (servo->type != SERVO_TYPE_POSITIONAL) ||
      (servo->max_angle_deg <= 0.0f) ||
      (servo->max_pulse_us <= servo->min_pulse_us))
  {
    return -1;
  }

  int result = -1;
  if (servo_enable(servo) != 0)
  {
    return -1;
  }

  uint16_t pulse = 0U;
  uint16_t mid_pulse = 0U;
  uint16_t expected_mid = (uint16_t)(servo->min_pulse_us +
      ((uint32_t)(servo->max_pulse_us - servo->min_pulse_us) / 2U));

  if ((servo_set_angle(servo, 0.0f) == 0) &&
      (servo_get_pulse_us(servo, &pulse) == 0) &&
      (pulse == servo->min_pulse_us) &&
      (servo_set_angle(servo, servo->max_angle_deg) == 0) &&
      (servo_get_pulse_us(servo, &pulse) == 0) &&
      (pulse == servo->max_pulse_us) &&
      (servo_set_angle(servo, servo->max_angle_deg / 2.0f) == 0) &&
      (servo_get_pulse_us(servo, &mid_pulse) == 0))
  {
    uint16_t difference = (mid_pulse >= expected_mid) ?
        (uint16_t)(mid_pulse - expected_mid) :
        (uint16_t)(expected_mid - mid_pulse);
    if (difference <= 1U)
    {
      result = 0;
    }
  }

  (void)servo_set_angle(servo, 0.0f);
  (void)servo_disable(servo);
  return result;
}

int cansat_hardware_checks_run(cansat_devices_t *devices,
                               cansat_hardware_check_t *result)
{
  if ((devices == NULL) || (result == NULL))
  {
    return -1;
  }

  memset(result, 0, sizeof(*result));
  (void)cansat_check_sensor_readings(devices, result);
  result->gnss_ok = (cansat_check_gnss(&devices->gnss, HAL_GetTick()) == 0) ? 1U : 0U;
  result->sd_readback_ok = (cansat_check_sd_readback(
      &devices->sdcard, CANSAT_SD_CHECK_LBA) == 0) ? 1U : 0U;
  result->radio_ok = (cansat_check_radio(&devices->radio) == 0) ? 1U : 0U;
  result->servo1_ok = (cansat_check_servo_travel(&devices->servo1) == 0) ? 1U : 0U;
  result->servo2_ok = (cansat_check_servo_travel(&devices->servo2) == 0) ? 1U : 0U;

  return ((result->sensors_ok != 0U) &&
          (result->gnss_ok != 0U) &&
          (result->sd_readback_ok != 0U) &&
          (result->radio_ok != 0U) &&
          (result->servo1_ok != 0U) &&
          (result->servo2_ok != 0U)) ? 0 : -1;
}
