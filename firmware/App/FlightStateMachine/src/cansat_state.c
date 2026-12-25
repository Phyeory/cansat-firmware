#include "cansat_state.h"
#include "cansat_frame.h"

#include <stdint.h>
#include <stddef.h>
#include <string.h>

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
        sm->apogee_confirm_count = 0U;
        sm->landing_confirm_count = 0U;
        return 0;
    }

    if (sm->state == CANSAT_STATE_INIT)
    {
        set_calibrated_thresholds(sm, calibration);
        sm->state = CANSAT_STATE_ASCENT;
    }
    else
    {
        if (sm->state == CANSAT_STATE_ASCENT)
        {
            if ((frame->valid_mask & CANSAT_FRAME_LSM6DSV_VALID) != 0U)
            {
                if (frame->imu.acc_y < 0.5f)
                {
                    sm->apogee_confirm_count++;
                }
                else
                {
                    sm->apogee_confirm_count = 0U;
                }
            }
            else
            {
                sm->apogee_confirm_count = 0U;
            }
        }
        else
        {
            sm->apogee_confirm_count = 0U;
        }

        if (sm->state == CANSAT_STATE_DESCENT)
        {
            if ((frame->valid_mask & CANSAT_FRAME_GNSS_VALID) != 0U)
            {
                if (frame->gps_alt_m < sm->thresholds.landing_altitude_m)
                {
                    sm->landing_confirm_count++;
                }
                else
                {
                    sm->landing_confirm_count = 0U;
                }
            }
            else
            {
                sm->landing_confirm_count = 0U;
            }
        }
        else
        {
            sm->landing_confirm_count = 0U;
        }

        if ((sm->state == CANSAT_STATE_ASCENT) &&
            (sm->apogee_confirm_count >= sm->thresholds.apogee_confirm_samples))
        {
            sm->state = CANSAT_STATE_DESCENT;
            sm->apogee_confirm_count = 0U;
            sm->landing_confirm_count = 0U;
        }

        if ((sm->state == CANSAT_STATE_DESCENT) &&
            (sm->landing_confirm_count >= sm->thresholds.landing_confirm_samples))
        {
            sm->state = CANSAT_STATE_LANDING;
            sm->landing_confirm_count = 0U;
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
