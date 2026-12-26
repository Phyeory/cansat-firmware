#include "cansat_state.h"
#include "cansat_frame.h"

#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* Accelerometer specific force below which the can counts as unpowered
 * [m/s^2]. */
#define CANSAT_APOGEE_ACC_Y_LIMIT 0.5f

static uint8_t ground_calibration_complete(const cansat_ground_reference_t *calibration)
{
    return (calibration != NULL) &&
           (calibration->pressure_valid != 0U) &&
           (calibration->altitude_valid != 0U) &&
           (calibration->gas_valid != 0U);
}

static void set_calibrated_thresholds(cansat_state_machine_t *sm,
                                      const cansat_ground_reference_t *calibration)
{
    sm->thresholds.liftoff_altitude_m = calibration->altitude_m;
    sm->thresholds.landing_altitude_m = calibration->altitude_m + 60.0f;
    sm->thresholds.apogee_confirm_samples = 20U;
    sm->thresholds.landing_confirm_samples = 50U;
}

static void clear_counters(cansat_state_machine_t *sm)
{
    sm->apogee_confirm_count = 0U;
    sm->landing_confirm_count = 0U;
    sm->apogee_miss_history = 0U;
    sm->apogee_window_frames = 0U;
    sm->landing_invalid_count = 0U;
}

static void clear_apogee_counters(cansat_state_machine_t *sm)
{
    sm->apogee_confirm_count = 0U;
    sm->apogee_miss_history = 0U;
    sm->apogee_window_frames = 0U;
}

static uint8_t count_bits(uint32_t value)
{
    uint8_t count = 0U;

    while (value != 0U)
    {
        count = (uint8_t)(count + (uint8_t)(value & 1U));
        value >>= 1;
    }
    return count;
}

/* Apogee test for one frame. Returns 1 when ASCENT is over.
 *
 * Each frame answers the question "is acc_y below the limit?". A frame with no
 * usable IMU sample counts as "no". The vote is won once
 * CANSAT_STATE_ACC_WINDOW answers have been seen and at most
 * CANSAT_STATE_ACC_MISSES of them are "no", so isolated vibration spikes or
 * skipped samples neither trigger the transition nor restart the count. The
 * vote must then be won for apogee_confirm_samples frames in a row, so a
 * signal that keeps crossing the limit does not count as a sustained drop. */
static uint8_t apogee_test(cansat_state_machine_t *sm, const cansat_frame_t *frame)
{
    uint32_t misses;
    uint32_t limit = sm->thresholds.apogee_confirm_samples;
    uint8_t answer_no = 1U;

    if ((frame->valid_mask & CANSAT_FRAME_LSM6DSV_VALID) != 0U)
    {
        answer_no = (frame->imu.acc_y < CANSAT_APOGEE_ACC_Y_LIMIT) ? 0 : 1;
    }

    sm->apogee_miss_history =
        ((sm->apogee_miss_history << 1) | (uint32_t)answer_no) & CANSAT_STATE_ACC_WINDOW_MASK;
    if (sm->apogee_window_frames < CANSAT_STATE_ACC_WINDOW)
    {
        sm->apogee_window_frames++;
    }

    misses = (uint32_t)count_bits(sm->apogee_miss_history);
    if ((sm->apogee_window_frames >= CANSAT_STATE_ACC_WINDOW) &&
        (misses <= CANSAT_STATE_ACC_MISSES))
    {
        if (sm->apogee_confirm_count < limit)
        {
            sm->apogee_confirm_count++;
        }
    }
    else
    {
        sm->apogee_confirm_count = 0U;
    }

    return (sm->apogee_confirm_count >= limit) ? 1U : 0U;
}

/* Landing test for one frame. Returns 1 when DESCENT is over.
 *
 * The count needs landing_confirm_samples consecutive fixes below the landing
 * altitude. A frame with no usable fix leaves the count where it is rather than
 * restarting it, so a fix that drops out now and then does not stop the count;
 * only losing the fix for as long as the whole count needs starts it again. A
 * fix above the altitude always restarts the count. */
static uint8_t landing_test(cansat_state_machine_t *sm, const cansat_frame_t *frame)
{
    uint32_t needed = sm->thresholds.landing_confirm_samples;

    if ((frame->valid_mask & CANSAT_FRAME_GNSS_VALID) != 0U)
    {
        sm->landing_invalid_count = 0U;
        if (frame->gps_alt_m < sm->thresholds.landing_altitude_m)
        {
            if (sm->landing_confirm_count < needed)
            {
                sm->landing_confirm_count++;
            }
        }
        else
        {
            sm->landing_confirm_count = 0U;
        }
    }
    else if (sm->landing_invalid_count < needed)
    {
        sm->landing_invalid_count++;
    }

    if (sm->landing_invalid_count >= needed)
    {
        sm->landing_confirm_count = 0U;
    }

    return (sm->landing_confirm_count >= needed) ? 1U : 0U;
}


int cansat_state_init(cansat_state_machine_t *sm,
                      const cansat_ground_reference_t *calibration)
{
    if ((sm == NULL) || (calibration == NULL))
    {
        return -1;
    }

    memset(sm, 0, sizeof(*sm));

    sm->state = CANSAT_STATE_INIT;
    if (ground_calibration_complete(calibration) != 0U)
    {
        set_calibrated_thresholds(sm, calibration);
        sm->state = CANSAT_STATE_ASCENT;
    }

    return 0;
}

/* Updates the state machine data*/

int cansat_state_update(cansat_state_machine_t *sm,
                        const cansat_frame_t *frame,
                        const cansat_ground_reference_t *calibration)
{
    if ((sm == NULL) || (frame == NULL) || (calibration == NULL))
    {
        return -1;
    }

    if (ground_calibration_complete(calibration) == 0U)
    {
        sm->state = CANSAT_STATE_INIT;
        clear_counters(sm);
        return 0;
    }

    if (sm->state == CANSAT_STATE_INIT)
    {
        set_calibrated_thresholds(sm, calibration);
        sm->state = CANSAT_STATE_ASCENT;
    }
    else
    {
        uint8_t apogee_reached = 0U;
        uint8_t landed = 0U;

        if (sm->state == CANSAT_STATE_ASCENT)
        {
            apogee_reached = apogee_test(sm, frame);
        }
        else
        {
            clear_apogee_counters(sm);
        }

        if (sm->state == CANSAT_STATE_DESCENT)
        {
            landed = landing_test(sm, frame);
        }
        else
        {
            sm->landing_confirm_count = 0U;
            sm->landing_invalid_count = 0U;
        }

        if (apogee_reached != 0U)
        {
            sm->state = CANSAT_STATE_DESCENT;
            clear_counters(sm);
        }

        if (landed != 0U)
        {
            sm->state = CANSAT_STATE_LANDING;
            clear_counters(sm);
        }
    }
    return 0;
}

/* Returns the current flight state of the state machine based on state machine data *sm*/
cansat_state_t cansat_state_get(const cansat_state_machine_t *sm)
{
    return (sm != NULL) ? sm->state : CANSAT_STATE_INIT;
}

uint32_t cansat_state_actions(cansat_state_t state)
{
    switch (state)
    {
    case CANSAT_STATE_DESCENT:
        return (uint32_t)CANSAT_ACTION_DEPLOY_PARACHUTE;
    case CANSAT_STATE_LANDING:
        return (uint32_t)CANSAT_ACTION_DEPLOY_FINS;
    case CANSAT_STATE_INIT:
    case CANSAT_STATE_ASCENT:
    default:
        return (uint32_t)CANSAT_ACTION_NONE;
    }
}
