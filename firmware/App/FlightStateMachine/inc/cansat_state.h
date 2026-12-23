#pragma once

#include "cansat_frame.h"
#include "cansat_ground_cal.h"

#include <stdint.h>

/* Flight phases. INIT is the pre-flight setup phase; the other four are the
 * flight states the state machine transitions between. */
typedef enum
{
  CANSAT_STATE_INIT,
  CANSAT_STATE_ASCENT,
  CANSAT_STATE_DESCENT,
  CANSAT_STATE_LANDING,
} cansat_state_t;

/* Transition thresholds calculated during initialization from the calibration
 * data and the initial frame. Altitudes are relative to the calibrated ground
 * reference. Confirmation counts require consecutive matching samples to avoid
 * transitioning on sensor noise. */
typedef struct
{
  float liftoff_altitude_m;            /* Altitude above ground reference that starts ASCENT. */
  float apogee_drop_m;                 /* Drop from peak altitude that starts DESCENT. */
  float landing_altitude_m;            /* Altitude above ground reference that can trigger LANDING. */
  uint32_t liftoff_confirm_samples;    /* Consecutive samples above liftoff threshold. */
  uint32_t apogee_confirm_samples;     /* Consecutive samples below apogee threshold. */
  uint32_t landing_confirm_samples;     /* Consecutive samples below landing threshold. */
} cansat_state_thresholds_t;

/* Persistent state machine context. This lives in cansat_app_t so the current
 * state, calibration data, latest frame, and transition history survive across
 * calls to cansat_state_update(). */
typedef struct
{
  cansat_state_t state;                /* Current flight state. */
  uint32_t state_entered_ms;           /* Timestamp when the current state was entered. */
  cansat_ground_reference_t calibration; /* Ground calibration data captured at startup. */
  cansat_frame_t frame;                /* Latest sensor frame processed by the state machine. */
  cansat_state_thresholds_t thresholds; /* Thresholds configured during initialization. */
  float baseline_pressure_hpa;         /* Reference pressure for barometric altitude. */
  float baseline_gnss_altitude_m;      /* Initial GNSS altitude for relative GNSS altitude. */
  float max_altitude_m;                /* Highest altitude seen during ASCENT. */
  uint32_t confirm_count;              /* Consecutive samples matching the next transition. */
  uint8_t calibration_valid;           /* Non-zero if calibration data is usable. */
  uint8_t frame_valid;                 /* Non-zero if a valid frame has been processed. */
  uint8_t pressure_baseline_valid;     /* Non-zero if the pressure baseline is set. */
  uint8_t gnss_baseline_valid;         /* Non-zero if the GNSS baseline is set. */
} cansat_state_machine_t;


/* Initialize the state machine, copy calibration data, and derive the
 * thresholds used by the flight states. Returns 0 on success, negative on
 * invalid arguments. */
int cansat_state_init(cansat_state_machine_t *sm,
                      const cansat_ground_reference_t *calibration);

/* Process one sensor frame and advance the state machine. Fills decision with
 * the resulting state and any requested actions. Returns 0 on success, negative
 * on invalid arguments. */
int cansat_state_update(cansat_state_machine_t *sm,
                        const cansat_frame_t *frame,
                        uint32_t now_ms);

/* Return the current flight state, or CANSAT_STATE_INIT if sm is NULL. */
cansat_state_t cansat_state_get(const cansat_state_machine_t *sm);
