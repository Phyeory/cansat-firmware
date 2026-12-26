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
 * calibration. Confirmation counts need sustained matching samples to avoid
 * transitioning on sensor noise. */
typedef struct
{
  float liftoff_altitude_m;            /* Altitude above ground reference that starts ASCENT. */
  float landing_altitude_m;            /* Altitude above ground reference that can trigger LANDING. */
  uint32_t apogee_confirm_samples;     /* Frames in a row the apogee vote must be won (see apogee_test). */
  uint32_t landing_confirm_samples;     /* Consecutive samples below landing threshold. */
} cansat_state_thresholds_t;

typedef enum
{
  CANSAT_ACTION_NONE = 0U,
  CANSAT_ACTION_DEPLOY_PARACHUTE = (1U << 0),
  CANSAT_ACTION_DEPLOY_FINS = (1U << 1)
} cansat_action_t;

/* Apogee vote. Every frame answers one question ("is acc_y below the limit?")
 * and the last CANSAT_STATE_ACC_WINDOW answers are remembered. The vote is won
 * while at most CANSAT_STATE_ACC_MISSES of them are "no", so a few vibration
 * spikes or missing samples do not restart the count. */
#define CANSAT_STATE_ACC_WINDOW 20U
#define CANSAT_STATE_ACC_MISSES 3U
#define CANSAT_STATE_ACC_WINDOW_MASK ((1UL << CANSAT_STATE_ACC_WINDOW) - 1UL)

/* Persistent state-machine state and transition counters. */
typedef struct cansat_state_machine
{
  cansat_state_t state;                /* Current flight state. */
  cansat_state_thresholds_t thresholds; /* Thresholds configured during initialization. */
  uint32_t apogee_confirm_count;       /* Frames in a row the apogee vote has been won. */
  uint32_t landing_confirm_count;      /* Consecutive samples below landing threshold. */
  uint32_t apogee_miss_history;        /* One bit per frame for the last CANSAT_STATE_ACC_WINDOW apogee answers; a set bit is a "no". */
  uint32_t apogee_window_frames;       /* Answers remembered so far, up to CANSAT_STATE_ACC_WINDOW. */
  uint32_t landing_invalid_count;      /* Frames in a row with no usable GNSS fix. */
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
