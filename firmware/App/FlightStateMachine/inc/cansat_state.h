#pragma once

#include "cansat_ground_cal.h"

#include <stdint.h>

typedef struct cansat_frame cansat_frame_t;

/* Flight phases. INIT is the pre-flight setup phase; the other four are the
 * flight states the state machine transitions between. */
typedef enum
{
  CANSAT_STATE_INIT,
  CANSAT_STATE_ASCENT,
  CANSAT_STATE_DESCENT,
  CANSAT_STATE_LANDING,
} cansat_state_t;

/* Transition thresholds calculated during initialization from the ground
 * calibration. Confirmation counts require consecutive matching samples to
 * avoid transitioning on sensor noise. */
typedef struct
{
  float liftoff_altitude_m;            /* Altitude above ground reference that starts ASCENT. */
  float landing_altitude_m;            /* Altitude above ground reference that can trigger LANDING. */
  uint32_t apogee_confirm_samples;     /* Consecutive samples below apogee threshold. */
  uint32_t landing_confirm_samples;     /* Consecutive samples below landing threshold. */
} cansat_state_thresholds_t;

typedef enum
{
  CANSAT_ACTION_NONE = 0U,
  CANSAT_ACTION_DEPLOY_PARACHUTE = (1U << 0),
  CANSAT_ACTION_DEPLOY_FINS = (1U << 1)
} cansat_action_t;

/* Persistent state-machine state and transition counters. */
typedef struct cansat_state_machine
{
  cansat_state_t state;                /* Current flight state. */
  cansat_state_thresholds_t thresholds; /* Thresholds configured during initialization. */
  uint32_t apogee_confirm_count;       /* Consecutive samples below apogee threshold. */
  uint32_t landing_confirm_count;      /* Consecutive samples below landing threshold. */
} cansat_state_machine_t;


/* Initialize the state machine and derive thresholds from calibration.
 * Returns 0 on success, negative on invalid arguments. */
int cansat_state_init(cansat_state_machine_t *sm,
                      const cansat_ground_reference_t *calibration);

/* Process one sensor frame and advance the state machine. Fills decision with
 * the resulting state and any requested actions. Returns 0 on success, negative
 * on invalid arguments. */
int cansat_state_update(cansat_state_machine_t *sm,
                        const cansat_frame_t *frame,
                        const cansat_ground_reference_t *calibration);

/* Return the current flight state, or CANSAT_STATE_INIT if sm is NULL. */
cansat_state_t cansat_state_get(const cansat_state_machine_t *sm);

/* Return the actuator action mask requested by a flight state. */
uint32_t cansat_state_actions(cansat_state_t state);
