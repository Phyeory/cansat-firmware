#include "cansat_state.h"

#include "cansat_app.h"

#include "cansat_frame.h"
#include "cansat_ground_cal.h"

#include <stdint.h>
#include <stddef.h>
#include <string.h>



int cansat_state_init(cansat_state_machine_t *sm,
                      const cansat_ground_reference_t *calibration)
{
    if ((sm == NULL) || (calibration == NULL))
    {
        return -1;
    }

    memset(sm, 0, sizeof(*sm));
    memset(&sm->thresholds, 0, sizeof(sm->thresholds));

    while(sm->calibration_valid != 0U)
    {
        /* Wait for the state machine to be reset before re-initializing. */
    sm->state = CANSAT_STATE_INIT;
    memcpy(&sm->calibration, calibration, sizeof(*calibration));
    sm->calibration_valid = (calibration->pressure_valid != 0U) & (calibration->altitude_valid != 0U) & (calibration->gas_valid != 0U) ? 1U : 0U;
    }

    sm->thresholds.liftoff_altitude_m = calibration->altitude_m;
    sm->thresholds.apogee_drop_m = 600.0f;
    sm->thresholds.landing_altitude_m = sm->thresholds.liftoff_altitude_m + 60.0;

    sm->thresholds.liftoff_confirm_samples = 10U;
    sm->thresholds.apogee_confirm_samples = 10U;
    sm->thresholds.landing_confirm_samples = 10U;

    sm->state = CANSAT_STATE_ASCENT;

    return 0;
}

/* Updates the state machine data*/

int cansat_state_update(cansat_state_machine_t *sm,
                        const cansat_frame_t *frame,
                        uint32_t now_ms)
{}


/* Returns the current flight state of the state machine based on state machine data *sm*/
cansat_state_t cansat_state_get(const cansat_state_machine_t *sm)
{
}
