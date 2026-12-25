#include "test_support.h"
#include "tests.h"

#include "cansat_config.h"
#include "cansat_hardware_checks.h"
#include "radio.h"
#include "servo.h"

#include <string.h>

int test_hardware_sensor_checks(void)
{
  cansat_devices_t devices;
  cansat_hardware_check_t result;
  memset(&devices, 0, sizeof(devices));
  memset(&result, 0, sizeof(result));

  TEST_ASSERT(cansat_check_bmp581(NULL) == -1);
  TEST_ASSERT(cansat_check_bme688(NULL) == -1);
  TEST_ASSERT(cansat_check_lsm6dsv(NULL) == -1);
  TEST_ASSERT(cansat_check_mlx90395(NULL) == -1);
  TEST_ASSERT(cansat_check_sht45(NULL) == -1);
  TEST_ASSERT(cansat_check_sensor_readings(NULL, &result) == -1);
  TEST_ASSERT(cansat_check_sensor_readings(&devices, NULL) == -1);

  TEST_ASSERT(cansat_check_sensor_readings(&devices, &result) == 0);
  TEST_ASSERT(result.bmp581_ok == 1U);
  TEST_ASSERT(result.bme688_ok == 1U);
  TEST_ASSERT(result.lsm6dsv_ok == 1U);
  TEST_ASSERT(result.mlx90395_ok == 1U);
  TEST_ASSERT(result.sht45_ok == 1U);
  TEST_ASSERT(result.sensors_ok == 1U);

  fake_sensors.bmp.pressure_hpa = 0.0f;
  TEST_ASSERT(cansat_check_bmp581(&devices.bmp581) == -1);
  fake_sensors.bmp.pressure_hpa = 1013.25f;
  TEST_ASSERT(cansat_check_bmp581(&devices.bmp581) == 0);
  fake_sensors.bmp_result = 0;
  TEST_ASSERT(cansat_check_bmp581(&devices.bmp581) == -1);
  fake_sensors.bmp_result = -1;
  TEST_ASSERT(cansat_check_bmp581(&devices.bmp581) == -1);
  fake_sensors.bmp_result = 1;

  fake_sensors.lsm.acc_x = 161.0f;
  TEST_ASSERT(cansat_check_lsm6dsv(&devices.lsm6dsv) == -1);
  fake_sensors.lsm.acc_x = 0.0f;
  TEST_ASSERT(cansat_check_lsm6dsv(&devices.lsm6dsv) == 0);
  fake_sensors.lsm_result = -1;
  TEST_ASSERT(cansat_check_lsm6dsv(&devices.lsm6dsv) == -1);
  fake_sensors.lsm_result = 1;

  fake_sensors.mlx.mag_x_uT = 5001.0f;
  TEST_ASSERT(cansat_check_mlx90395(&devices.mlx90395) == -1);
  fake_sensors.mlx.mag_x_uT = 20.0f;
  TEST_ASSERT(cansat_check_mlx90395(&devices.mlx90395) == 0);
  fake_sensors.mlx_zero_reads = 4U;
  fake_hal.delay_calls = 0U;
  TEST_ASSERT(cansat_check_mlx90395(&devices.mlx90395) == 0);
  TEST_ASSERT(fake_hal.delay_calls == 4U);
  fake_sensors.mlx_zero_reads = 5U;
  TEST_ASSERT(cansat_check_mlx90395(&devices.mlx90395) == -1);

  fake_sensors.sht.rh_pct = 101.0f;
  TEST_ASSERT(cansat_check_sht45(&devices.sht45) == -1);
  fake_sensors.sht.rh_pct = 47.0f;
  TEST_ASSERT(cansat_check_sht45(&devices.sht45) == 0);
  fake_sensors.sht_start_result = -1;
  TEST_ASSERT(cansat_check_sht45(&devices.sht45) == -1);
  fake_sensors.sht_start_result = 0;
  fake_sensors.sht_result = 0;
  TEST_ASSERT(cansat_check_sht45(&devices.sht45) == -1);
  fake_sensors.sht_result = 1;

  fake_sensors.bme.gas_resistance_ohm = 0.0f;
  TEST_ASSERT(cansat_check_bme688(&devices.bme688) == -1);
  fake_sensors.bme.gas_resistance_ohm = 80000.0f;
  TEST_ASSERT(cansat_check_bme688(&devices.bme688) == 0);
  fake_sensors.bme_start_result = -1;
  TEST_ASSERT(cansat_check_bme688(&devices.bme688) == -1);
  fake_sensors.bme_start_result = 0;
  fake_sensors.bme_zero_reads = 2U;
  fake_hal.delay_calls = 0U;
  TEST_ASSERT(cansat_check_bme688(&devices.bme688) == 0);
  TEST_ASSERT(fake_hal.delay_calls == 3U);
  fake_sensors.bme_zero_reads = 10U;
  TEST_ASSERT(cansat_check_bme688(&devices.bme688) == -1);
  fake_sensors.bme_zero_reads = 0U;
  fake_sensors.bme_result = -1;
  TEST_ASSERT(cansat_check_bme688(&devices.bme688) == -1);
  fake_sensors.bme_result = 1;

  fake_sensors.sht_result = 0;
  TEST_ASSERT(cansat_check_sensor_readings(&devices, &result) == -1);
  TEST_ASSERT(result.sht45_ok == 0U);
  TEST_ASSERT(result.sensors_ok == 0U);
  return 0;
}

int test_hardware_sd_radio_servo(void)
{
  sdcard_t sd;
  memset(&sd, 0, sizeof(sd));
  TEST_ASSERT(cansat_check_sd_readback(NULL, CANSAT_SD_CHECK_LBA) == -1);
  TEST_ASSERT(cansat_check_sd_readback(&sd, CANSAT_SD_CHECK_LBA) == 0);
  TEST_ASSERT(fake_sd_written[CANSAT_SD_CHECK_LBA] == 1U);
  fake_sd_read_flip_offset = 17;
  TEST_ASSERT(cansat_check_sd_readback(&sd, CANSAT_SD_CHECK_LBA) == -1);

  fake_devices_reset();
  fake_sd_write_result = -1;
  TEST_ASSERT(cansat_check_sd_readback(&sd, CANSAT_SD_CHECK_LBA) == -1);
  fake_devices_reset();
  fake_sd_read_result = -1;
  TEST_ASSERT(cansat_check_sd_readback(&sd, CANSAT_SD_CHECK_LBA) == -1);
  fake_devices_reset();

  SPI_HandleTypeDef spi;
  GPIO_TypeDef cs;
  GPIO_TypeDef reset;
  radio_t radio;
  memset(&spi, 0, sizeof(spi));
  memset(&cs, 0, sizeof(cs));
  memset(&reset, 0, sizeof(reset));
  memset(&radio, 0, sizeof(radio));
  TEST_ASSERT(cansat_check_radio(NULL) == -1);
  TEST_ASSERT(radio_init(&radio, &spi, &cs, 1U, &reset, 2U,
                         RADIO_DEFAULT_FREQUENCY_HZ,
                         RADIO_DEFAULT_POWER_DBM) == 0);
  TEST_ASSERT(cansat_check_radio(&radio) == 0);
  radio.frequency_hz = 433000000U;
  TEST_ASSERT(cansat_check_radio(&radio) == -1);
  radio.frequency_hz = RADIO_DEFAULT_FREQUENCY_HZ;
  TEST_ASSERT(cansat_check_radio(&radio) == 0);
  fake_hal.regs[0x1D] ^= 0x01U;
  TEST_ASSERT(cansat_check_radio(&radio) == -1);
  fake_hal.regs[0x1D] ^= 0x01U;
  TEST_ASSERT(cansat_check_radio(&radio) == 0);

  TIM_HandleTypeDef tim;
  GPIO_TypeDef enable;
  servo_t servo;
  memset(&tim, 0, sizeof(tim));
  memset(&enable, 0, sizeof(enable));
  memset(&servo, 0, sizeof(servo));
  TEST_ASSERT(cansat_check_servo_travel(NULL) == -1);
  TEST_ASSERT(servo_init(&servo, &tim, TIM_CHANNEL_1, &enable, 1U) == 0);
  TEST_ASSERT(cansat_check_servo_travel(&servo) == 0);
  TEST_ASSERT(tim.compare[TIM_CHANNEL_1] == SERVO_SG90_MIN_PULSE_US);
  TEST_ASSERT(servo.enabled == 0U);

  fake_hal.pwm_start_fail = 1U;
  TEST_ASSERT(cansat_check_servo_travel(&servo) == -1);
  fake_hal.pwm_start_fail = 0U;
  TEST_ASSERT(servo_configure_continuous(&servo, SERVO_M0090_MIN_PULSE_US,
                                         SERVO_M0090_MAX_PULSE_US,
                                         SERVO_CENTER_PULSE_US) == 0);
  TEST_ASSERT(cansat_check_servo_travel(&servo) == -1);
  servo.tim = NULL;
  TEST_ASSERT(cansat_check_servo_travel(&servo) == -1);
  return 0;
}
