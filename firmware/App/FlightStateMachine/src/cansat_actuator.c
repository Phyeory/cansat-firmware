#include "cansat_actuator.h"

#include <stddef.h>
#include <string.h>

static int servo_ready(const servo_t *servo)
{
  return ((servo != NULL) && (servo->tim != NULL)) ? 1 : 0;
}

static int deploy_servo(servo_t *servo, float angle_deg)
{
  if (servo_ready(servo) == 0)
  {
    return -1;
  }
  if (servo_set_angle(servo, angle_deg) != 0)
  {
    return -1;
  }
  return servo_enable(servo);
}

int cansat_actuator_init(cansat_actuator_t *actuator,
                         servo_t *parachute,
                         servo_t *fins)
{
  if ((actuator == NULL) || (servo_ready(parachute) == 0) ||
      (servo_ready(fins) == 0))
  {
    return -1;
  }

  memset(actuator, 0, sizeof(*actuator));
  actuator->parachute = parachute;
  actuator->fins = fins;

  if ((servo_disable(parachute) != 0) || (servo_disable(fins) != 0))
  {
    return -1;
  }

  actuator->initialized = 1U;
  return 0;
}

int cansat_actuator_arm(cansat_actuator_t *actuator)
{
  if ((actuator == NULL) || (actuator->initialized == 0U) ||
      (servo_ready(actuator->parachute) == 0) ||
      (servo_ready(actuator->fins) == 0))
  {
    return -1;
  }

  actuator->armed = 1U;
  return 0;
}

int cansat_actuator_disarm(cansat_actuator_t *actuator)
{
  if ((actuator == NULL) || (actuator->initialized == 0U))
  {
    return -1;
  }

  actuator->armed = 0U;
  actuator->parachute_deployed = 0U;
  actuator->fins_deployed = 0U;

  int result = 0;
  if ((servo_ready(actuator->parachute) != 0) &&
      (servo_disable(actuator->parachute) != 0))
  {
    result = -1;
  }
  if ((servo_ready(actuator->fins) != 0) &&
      (servo_disable(actuator->fins) != 0))
  {
    result = -1;
  }
  return result;
}

int cansat_actuator_apply(cansat_actuator_t *actuator, uint32_t actions)
{
  if ((actuator == NULL) || (actuator->initialized == 0U))
  {
    return -1;
  }
  if ((actions & ~((uint32_t)CANSAT_ACTION_DEPLOY_PARACHUTE |
                   (uint32_t)CANSAT_ACTION_DEPLOY_FINS)) != 0U)
  {
    return -1;
  }
  if (actuator->armed == 0U)
  {
    return 0;
  }

  if (((actions & (uint32_t)CANSAT_ACTION_DEPLOY_PARACHUTE) != 0U) &&
      (actuator->parachute_deployed == 0U))
  {
    if ((servo_ready(actuator->parachute) == 0) ||
        (deploy_servo(actuator->parachute,
                      actuator->parachute->max_angle_deg) != 0))
    {
      return -1;
    }
    actuator->parachute_deployed = 1U;
  }

  if (((actions & (uint32_t)CANSAT_ACTION_DEPLOY_FINS) != 0U) &&
      (actuator->fins_deployed == 0U))
  {
    if ((servo_ready(actuator->fins) == 0) ||
        (deploy_servo(actuator->fins, actuator->fins->max_angle_deg) != 0))
    {
      return -1;
    }
    actuator->fins_deployed = 1U;
  }

  return 0;
}

uint8_t cansat_actuator_is_armed(const cansat_actuator_t *actuator)
{
  return ((actuator != NULL) && (actuator->armed != 0U)) ? 1U : 0U;
}
