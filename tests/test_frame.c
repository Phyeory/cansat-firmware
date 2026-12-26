#include "test_support.h"
#include "tests.h"

#include "cansat_frame.h"
#include "cansat_state.h"

#include <string.h>

/* Hand `readings` heater-step readings to the gas pipeline. The BME688
 * fields of a frame come only from a completed heater step, and the pipeline
 * is started on the Bosch heater profile here in every build. */
static int feed_gas(cansat_devices_t *devices, uint32_t tick, uint8_t readings)
{
#if CANSAT_BSEC_AVAILABLE
  fake_bsec.init_result = BSEC_E_CONFIG_FAIL;
#endif
  fake_sensors.bme_scan = fake_sensors.bme;
  fake_sensors.bme_scan_ready = readings;
  if (devices->gas.active == 0U)
  {
    TEST_ASSERT(cansat_gas_init(&devices->gas, &devices->bme688) == 0);
    TEST_ASSERT(cansat_gas_set_active(&devices->gas, 1U) == 0);
  }
  cansat_gas_update(&devices->gas, tick);
  return 0;
}

int test_frame_capture_and_gnss(void)
{
  cansat_devices_t devices;
  cansat_state_machine_t state;
  cansat_frame_t frame;
  memset(&devices, 0, sizeof(devices));
  memset(&state, 0, sizeof(state));
  memset(&frame, 0, sizeof(frame));

  fake_hal.tick = 1000U;
  devices.gnss.fix = 1U;
  devices.gnss.last_update_ms = 1000U;
  devices.gnss.lat_deg = 48.5;
  devices.gnss.lon_deg = 11.25;
  devices.gnss.alt_m = 120.5f;
  devices.gnss.sats = 8U;

  state.state = CANSAT_STATE_ASCENT;
  cansat_frame_capture(&frame, &devices, &state);
  TEST_ASSERT(frame.t_ms == 1000U);
  TEST_ASSERT(frame.valid_mask ==
              (uint8_t)(CANSAT_FRAME_LSM6DSV_VALID |
                        CANSAT_FRAME_MLX90395_VALID |
                        CANSAT_FRAME_GNSS_VALID));
  TEST_ASSERT(frame.imu.acc_z == 9.81f);
  TEST_ASSERT(frame.mag.mag_x_uT == 20.0f);
  TEST_ASSERT(frame.lat_deg == 48.5);
  TEST_ASSERT(frame.lon_deg == 11.25);
  TEST_ASSERT(frame.gps_alt_m == 120.5f);
  TEST_ASSERT(frame.sats == 8U);

  memset(&frame, 0, sizeof(frame));
  fake_hal.tick = 1500U;
  devices.gnss.last_update_ms = 1500U;
  state.state = CANSAT_STATE_DESCENT;
  TEST_ASSERT(feed_gas(&devices, fake_hal.tick, 1U) == 0);
  cansat_frame_capture(&frame, &devices, &state);
  TEST_ASSERT(frame.valid_mask ==
              (uint8_t)(CANSAT_FRAME_BMP581_VALID |
                        CANSAT_FRAME_BME688_VALID |
                        CANSAT_FRAME_LSM6DSV_VALID |
                        CANSAT_FRAME_MLX90395_VALID |
                        CANSAT_FRAME_SHT45_VALID |
                        CANSAT_FRAME_GNSS_VALID));
  TEST_ASSERT(frame.bmp581.temp_c == 21.5f);
  TEST_ASSERT(frame.bme688.rh_pct == 45.0f);
  TEST_ASSERT(frame.bme688.heater_step == 0U);
  TEST_ASSERT(frame.gas_heater_temp_c == 320U);
  TEST_ASSERT(frame.sht45.temp_c == 21.2f);

  /* One heater step per row: the next frame takes the next reading. */
  memset(&frame, 0, sizeof(frame));
  fake_hal.tick = 1600U;
  fake_sensors.bme_scan_step = 1U;
  TEST_ASSERT(feed_gas(&devices, fake_hal.tick, 1U) == 0);
  cansat_frame_capture(&frame, &devices, &state);
  TEST_ASSERT(frame.bme688.heater_step == 1U);
  TEST_ASSERT(frame.gas_heater_temp_c == 100U);

  /* Nothing new from the sensor: no BME688 fields in this row. */
  memset(&frame, 0, sizeof(frame));
  cansat_frame_capture(&frame, &devices, &state);
  TEST_ASSERT((frame.valid_mask & CANSAT_FRAME_BME688_VALID) == 0U);
  TEST_ASSERT((frame.valid_mask & CANSAT_FRAME_BSEC_VALID) == 0U);

  memset(&frame, 0, sizeof(frame));
  frame.lat_deg = 99.0;
  frame.gps_alt_m = 999.0f;
  frame.sats = 42U;
  fake_hal.tick = 4000U;
  state.state = CANSAT_STATE_ASCENT;
  cansat_frame_capture(&frame, &devices, &state);
  TEST_ASSERT((frame.valid_mask & CANSAT_FRAME_GNSS_VALID) == 0U);
  TEST_ASSERT(devices.gnss.fix == 0U);
  TEST_ASSERT(devices.gnss.sats == 0U);
  TEST_ASSERT(frame.lat_deg == 99.0);
  TEST_ASSERT(frame.gps_alt_m == 999.0f);
  TEST_ASSERT(frame.sats == 42U);

  fake_devices_reset();
  fake_hal.tick = 5000U;
  devices.gnss.fix = 1U;
  devices.gnss.last_update_ms = 5000U;
  devices.gnss.sats = 5U;
  fake_sensors.bmp_result = 0;
  fake_sensors.lsm_result = -1;
  fake_sensors.sht_result = 0;
  state.state = CANSAT_STATE_DESCENT;
  /* The pipeline was already started; the reset fakes hand out one more reading. */
  TEST_ASSERT(feed_gas(&devices, fake_hal.tick, 1U) == 0);
  cansat_frame_capture(&frame, &devices, &state);
  TEST_ASSERT((frame.valid_mask & CANSAT_FRAME_BMP581_VALID) == 0U);
  TEST_ASSERT((frame.valid_mask & CANSAT_FRAME_LSM6DSV_VALID) == 0U);
  TEST_ASSERT((frame.valid_mask & CANSAT_FRAME_SHT45_VALID) == 0U);
  TEST_ASSERT((frame.valid_mask & CANSAT_FRAME_BME688_VALID) != 0U);
  TEST_ASSERT((frame.valid_mask & CANSAT_FRAME_MLX90395_VALID) != 0U);
  TEST_ASSERT((frame.valid_mask & CANSAT_FRAME_GNSS_VALID) != 0U);

  cansat_frame_capture(NULL, &devices, &state);
  cansat_frame_capture(&frame, NULL, &state);
  cansat_frame_capture(&frame, &devices, NULL);
  return 0;
}
