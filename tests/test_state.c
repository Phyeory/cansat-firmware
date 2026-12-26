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

static int feed(cansat_state_machine_t *sm, const cansat_frame_t *frame,
                const cansat_ground_reference_t *calibration, uint32_t count)
{
  for (uint32_t i = 0U; i < count; i++)
  {
    TEST_ASSERT(cansat_state_update(sm, frame, calibration) == 0);
  }
  return 0;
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

  /* The vote needs a full window of answers before it can be won. */
  feed(&sm, &low, &calibration, 19U);
  TEST_ASSERT(sm.state == CANSAT_STATE_ASCENT);
  TEST_ASSERT(sm.apogee_confirm_count == 0U);

  TEST_ASSERT(cansat_state_update(&sm, &low, &calibration) == 0);
  TEST_ASSERT(sm.apogee_confirm_count == 1U);
  TEST_ASSERT(sm.state == CANSAT_STATE_ASCENT);

  /* One high frame is a single "no" in the window: the vote stays won. */
  TEST_ASSERT(cansat_state_update(&sm, &high, &calibration) == 0);
  TEST_ASSERT(sm.apogee_confirm_count == 2U);

  feed(&sm, &low, &calibration, 17U);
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

  feed(&sm, &below_landing, &calibration, 10U);
  TEST_ASSERT(sm.landing_confirm_count == 10U);
  TEST_ASSERT(sm.state == CANSAT_STATE_DESCENT);

  TEST_ASSERT(cansat_state_update(&sm, &at_landing, &calibration) == 0);
  TEST_ASSERT(sm.landing_confirm_count == 0U);

  feed(&sm, &below_landing, &calibration, 49U);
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

/* A real drop in acc_y must still be detected while vibration spikes and
 * skipped samples land inside the window: at most three of the last twenty
 * frames may say "no" without costing any time. */
int test_state_apogee_vote_tolerates_spikes(void)
{
  cansat_ground_reference_t calibration = complete_calibration();
  cansat_frame_t low = imu_frame(0.25f, CANSAT_FRAME_LSM6DSV_VALID);
  cansat_frame_t high = imu_frame(25.0f, CANSAT_FRAME_LSM6DSV_VALID);
  cansat_frame_t no_imu = imu_frame(0.25f, 0U);
  cansat_state_machine_t sm;

  TEST_ASSERT(cansat_state_init(&sm, &calibration) == 0);

  /* Three isolated spikes in the first twenty frames. */
  feed(&sm, &low, &calibration, 5U);
  feed(&sm, &high, &calibration, 1U);
  feed(&sm, &low, &calibration, 6U);
  feed(&sm, &high, &calibration, 1U);
  feed(&sm, &low, &calibration, 6U);
  feed(&sm, &high, &calibration, 1U);
  TEST_ASSERT(sm.apogee_window_frames == 20U);
  /* Newest answer is bit 0: the spikes were frames 5, 12 and 19. */
  TEST_ASSERT(sm.apogee_miss_history == ((1UL << 14) | (1UL << 7) | 1UL));
  TEST_ASSERT(sm.apogee_confirm_count == 1U);
  TEST_ASSERT(sm.state == CANSAT_STATE_ASCENT);

  /* Detected as early as a clean signal: frame 39. */
  feed(&sm, &low, &calibration, 18U);
  TEST_ASSERT(sm.state == CANSAT_STATE_ASCENT);
  feed(&sm, &low, &calibration, 1U);
  TEST_ASSERT(sm.state == CANSAT_STATE_DESCENT);

  /* Frames with no IMU sample are "no" answers too. */
  TEST_ASSERT(cansat_state_init(&sm, &calibration) == 0);
  feed(&sm, &low, &calibration, 17U);
  feed(&sm, &no_imu, &calibration, 3U);
  TEST_ASSERT(sm.state == CANSAT_STATE_ASCENT);
  TEST_ASSERT(sm.apogee_confirm_count == 1U);
  feed(&sm, &low, &calibration, 18U);
  TEST_ASSERT(sm.state == CANSAT_STATE_ASCENT);
  feed(&sm, &low, &calibration, 1U);
  TEST_ASSERT(sm.state == CANSAT_STATE_DESCENT);

  /* A fourth "no" inside the window loses the vote and restarts the hold. */
  TEST_ASSERT(cansat_state_init(&sm, &calibration) == 0);
  feed(&sm, &low, &calibration, 25U);
  TEST_ASSERT(sm.apogee_confirm_count == 6U);
  feed(&sm, &high, &calibration, 3U);
  TEST_ASSERT(sm.apogee_confirm_count == 9U);
  feed(&sm, &high, &calibration, 1U);
  TEST_ASSERT(sm.state == CANSAT_STATE_ASCENT);
  TEST_ASSERT(sm.apogee_confirm_count == 0U);
  /* The vote is won again once the oldest spike has scrolled out of the
   * window (frame 45), and the hold starts from zero. */
  feed(&sm, &low, &calibration, 16U);
  TEST_ASSERT(sm.apogee_confirm_count == 0U);
  feed(&sm, &low, &calibration, 1U);
  TEST_ASSERT(sm.apogee_confirm_count == 1U);
  feed(&sm, &low, &calibration, 19U);
  TEST_ASSERT(sm.state == CANSAT_STATE_DESCENT);
  return 0;
}

/* acc_y that keeps crossing the limit is noise, not a sustained drop: the
 * transition must wait for a real one. The frames come from a fixed
 * pseudo-random sequence so half of them read low. */
int test_state_apogee_needs_sustained_drop(void)
{
  cansat_ground_reference_t calibration = complete_calibration();
  cansat_frame_t frame = imu_frame(0.25f, CANSAT_FRAME_LSM6DSV_VALID);
  cansat_state_machine_t sm;
  uint32_t random = 0x12345678U;

  TEST_ASSERT(cansat_state_init(&sm, &calibration) == 0);

  for (uint32_t i = 0U; i < 2000U; i++)
  {
    random = random * 1103515245U + 12345U;
    frame.imu.acc_y = ((random >> 16) & 1U) != 0U ? 0.25f : 0.75f;
    TEST_ASSERT(cansat_state_update(&sm, &frame, &calibration) == 0);
  }
  TEST_ASSERT(sm.state == CANSAT_STATE_ASCENT);
  TEST_ASSERT(sm.apogee_confirm_count < 20U);

  frame.imu.acc_y = 0.25f;
  feed(&sm, &frame, &calibration, 60U);
  TEST_ASSERT(sm.state == CANSAT_STATE_DESCENT);
  return 0;
}

/* A GNSS fix that drops out must not throw away the altitude evidence
 * gathered so far; only a fix above the landing altitude does that. */
int test_state_landing_holds_through_fix_dropouts(void)
{
  cansat_ground_reference_t calibration = complete_calibration();
  cansat_frame_t below = imu_frame(0.25f, CANSAT_FRAME_GNSS_VALID);
  cansat_frame_t no_fix = imu_frame(0.25f, 0U);
  cansat_state_machine_t sm;

  below.gps_alt_m = 159.0f;
  TEST_ASSERT(cansat_state_init(&sm, &calibration) == 0);
  sm.state = CANSAT_STATE_DESCENT;

  feed(&sm, &below, &calibration, 30U);
  TEST_ASSERT(sm.landing_confirm_count == 30U);
  feed(&sm, &no_fix, &calibration, 10U);
  TEST_ASSERT(sm.landing_confirm_count == 30U);
  TEST_ASSERT(sm.landing_invalid_count == 10U);
  TEST_ASSERT(sm.state == CANSAT_STATE_DESCENT);
  feed(&sm, &below, &calibration, 20U);
  TEST_ASSERT(sm.landing_invalid_count == 0U);
  TEST_ASSERT(sm.state == CANSAT_STATE_LANDING);

  /* Losing the fix for as long as the whole count needs starts it again. */
  TEST_ASSERT(cansat_state_init(&sm, &calibration) == 0);
  sm.state = CANSAT_STATE_DESCENT;
  feed(&sm, &below, &calibration, 30U);
  feed(&sm, &no_fix, &calibration, 49U);
  TEST_ASSERT(sm.landing_confirm_count == 30U);
  feed(&sm, &no_fix, &calibration, 1U);
  TEST_ASSERT(sm.landing_confirm_count == 0U);
  TEST_ASSERT(sm.state == CANSAT_STATE_DESCENT);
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

  /* A frame without an IMU sample is one "no" in the vote, not a restart. */
  TEST_ASSERT(cansat_state_init(&sm, &calibration) == 0);
  feed(&sm, &low, &calibration, 19U);
  TEST_ASSERT(cansat_state_update(&sm, &no_imu, &calibration) == 0);
  TEST_ASSERT(sm.apogee_confirm_count == 1U);
  TEST_ASSERT(sm.state == CANSAT_STATE_ASCENT);

  feed(&sm, &low, &calibration, 19U);
  TEST_ASSERT(sm.state == CANSAT_STATE_DESCENT);

  feed(&sm, &no_gnss, &calibration, 10U);
  TEST_ASSERT(sm.landing_confirm_count == 0U);
  TEST_ASSERT(sm.state == CANSAT_STATE_DESCENT);

  /* Counters of a state that is no longer active stay cleared. */
  TEST_ASSERT(cansat_state_init(&sm, &calibration) == 0);
  sm.apogee_miss_history = 0xFFFFFFFFU;
  sm.apogee_window_frames = CANSAT_STATE_ACC_WINDOW;
  sm.state = CANSAT_STATE_LANDING;
  TEST_ASSERT(cansat_state_update(&sm, &low, &calibration) == 0);
  TEST_ASSERT(sm.apogee_miss_history == 0U);
  TEST_ASSERT(sm.apogee_window_frames == 0U);
  TEST_ASSERT(sm.landing_confirm_count == 0U);
  TEST_ASSERT(sm.state == CANSAT_STATE_LANDING);
  return 0;
}
