#include "test_support.h"
#include "tests.h"

#include "cansat_frame.h"
#include "cansat_ground_cal.h"
#include "cansat_state.h"

#include <string.h>

static cansat_ground_reference_t complete_calibration(void)
{
  cansat_ground_reference_t calibration;
  memset(&calibration, 0, sizeof(calibration));
  calibration.pressure_valid = 1U;
  calibration.altitude_valid = 1U;
  calibration.gas_valid = 1U;
  calibration.altitude_m = 100.0f;
  calibration.pressure_hpa = 1013.25f;
  calibration.temperature_c = 21.0f;
  calibration.humidity_pct = 45.0f;
  calibration.gas_resistance_ohm = 80000.0f;
  return calibration;
}

static cansat_frame_t imu_frame(float acc_y, uint8_t valid_mask)
{
  cansat_frame_t frame;
  memset(&frame, 0, sizeof(frame));
  frame.valid_mask = valid_mask;
  frame.imu.acc_y = acc_y;
  return frame;
}

int test_state_init_and_transitions(void)
{
  cansat_state_machine_t sm;
  cansat_ground_reference_t calibration = complete_calibration();

  TEST_ASSERT(cansat_state_init(&sm, &calibration) == 0);
  TEST_ASSERT(sm.state == CANSAT_STATE_ASCENT);
  TEST_ASSERT(sm.thresholds.liftoff_altitude_m == 100.0f);
  TEST_ASSERT(sm.thresholds.landing_altitude_m == 160.0f);
  TEST_ASSERT(sm.thresholds.apogee_confirm_samples == 20U);
  TEST_ASSERT(sm.thresholds.landing_confirm_samples == 50U);
  TEST_ASSERT(sm.apogee_confirm_count == 0U);
  TEST_ASSERT(sm.landing_confirm_count == 0U);

  cansat_frame_t low = imu_frame(0.25f, CANSAT_FRAME_LSM6DSV_VALID);
  cansat_frame_t high = imu_frame(1.0f, CANSAT_FRAME_LSM6DSV_VALID);

  for (uint32_t i = 0U; i < 5U; i++)
  {
    TEST_ASSERT(cansat_state_update(&sm, &low, &calibration) == 0);
  }
  TEST_ASSERT(sm.apogee_confirm_count == 5U);
  TEST_ASSERT(sm.state == CANSAT_STATE_ASCENT);

  TEST_ASSERT(cansat_state_update(&sm, &high, &calibration) == 0);
  TEST_ASSERT(sm.apogee_confirm_count == 0U);

  for (uint32_t i = 0U; i < 19U; i++)
  {
    TEST_ASSERT(cansat_state_update(&sm, &low, &calibration) == 0);
  }
  TEST_ASSERT(sm.state == CANSAT_STATE_ASCENT);
  TEST_ASSERT(sm.apogee_confirm_count == 19U);

  TEST_ASSERT(cansat_state_update(&sm, &low, &calibration) == 0);
  TEST_ASSERT(sm.state == CANSAT_STATE_DESCENT);
  TEST_ASSERT(sm.apogee_confirm_count == 0U);
  TEST_ASSERT(sm.landing_confirm_count == 0U);

  cansat_frame_t below_landing = imu_frame(0.25f, CANSAT_FRAME_GNSS_VALID);
  below_landing.gps_alt_m = 159.0f;
  cansat_frame_t at_landing = imu_frame(0.25f, CANSAT_FRAME_GNSS_VALID);
  at_landing.gps_alt_m = 160.0f;

  for (uint32_t i = 0U; i < 10U; i++)
  {
    TEST_ASSERT(cansat_state_update(&sm, &below_landing, &calibration) == 0);
  }
  TEST_ASSERT(sm.landing_confirm_count == 10U);
  TEST_ASSERT(sm.state == CANSAT_STATE_DESCENT);

  TEST_ASSERT(cansat_state_update(&sm, &at_landing, &calibration) == 0);
  TEST_ASSERT(sm.landing_confirm_count == 0U);

  for (uint32_t i = 0U; i < 49U; i++)
  {
    TEST_ASSERT(cansat_state_update(&sm, &below_landing, &calibration) == 0);
  }
  TEST_ASSERT(sm.state == CANSAT_STATE_DESCENT);
  TEST_ASSERT(sm.landing_confirm_count == 49U);

  TEST_ASSERT(cansat_state_update(&sm, &below_landing, &calibration) == 0);
  TEST_ASSERT(sm.state == CANSAT_STATE_LANDING);
  TEST_ASSERT(sm.landing_confirm_count == 0U);
  TEST_ASSERT(cansat_state_get(&sm) == CANSAT_STATE_LANDING);

  TEST_ASSERT(cansat_state_update(&sm, &below_landing, &calibration) == 0);
  TEST_ASSERT(sm.state == CANSAT_STATE_LANDING);
  return 0;
}

int test_state_error_paths(void)
{
  cansat_state_machine_t sm;
  cansat_ground_reference_t calibration = complete_calibration();
  cansat_frame_t low = imu_frame(0.25f, CANSAT_FRAME_LSM6DSV_VALID);
  cansat_frame_t no_imu = imu_frame(0.25f, 0U);
  cansat_frame_t no_gnss = imu_frame(0.25f, 0U);

  TEST_ASSERT(cansat_state_init(NULL, &calibration) == -1);
  TEST_ASSERT(cansat_state_init(&sm, NULL) == -1);
  TEST_ASSERT(cansat_state_init(&sm, &calibration) == 0);
  TEST_ASSERT(cansat_state_update(NULL, &low, &calibration) == -1);
  TEST_ASSERT(cansat_state_update(&sm, NULL, &calibration) == -1);
  TEST_ASSERT(cansat_state_update(&sm, &low, NULL) == -1);
  TEST_ASSERT(cansat_state_get(NULL) == CANSAT_STATE_INIT);

  cansat_ground_reference_t incomplete = calibration;
  incomplete.gas_valid = 0U;
  TEST_ASSERT(cansat_state_init(&sm, &incomplete) == 0);
  TEST_ASSERT(sm.state == CANSAT_STATE_INIT);

  sm.state = CANSAT_STATE_ASCENT;
  sm.apogee_confirm_count = 7U;
  sm.landing_confirm_count = 9U;
  TEST_ASSERT(cansat_state_update(&sm, &low, &incomplete) == 0);
  TEST_ASSERT(sm.state == CANSAT_STATE_INIT);
  TEST_ASSERT(sm.apogee_confirm_count == 0U);
  TEST_ASSERT(sm.landing_confirm_count == 0U);

  TEST_ASSERT(cansat_state_init(&sm, &calibration) == 0);
  for (uint32_t i = 0U; i < 19U; i++)
  {
    TEST_ASSERT(cansat_state_update(&sm, &low, &calibration) == 0);
  }
  TEST_ASSERT(cansat_state_update(&sm, &no_imu, &calibration) == 0);
  TEST_ASSERT(sm.apogee_confirm_count == 0U);
  TEST_ASSERT(sm.state == CANSAT_STATE_ASCENT);

  for (uint32_t i = 0U; i < 20U; i++)
  {
    TEST_ASSERT(cansat_state_update(&sm, &low, &calibration) == 0);
  }
  TEST_ASSERT(sm.state == CANSAT_STATE_DESCENT);

  for (uint32_t i = 0U; i < 10U; i++)
  {
    TEST_ASSERT(cansat_state_update(&sm, &no_gnss, &calibration) == 0);
  }
  TEST_ASSERT(sm.landing_confirm_count == 0U);
  TEST_ASSERT(sm.state == CANSAT_STATE_DESCENT);
  return 0;
}
