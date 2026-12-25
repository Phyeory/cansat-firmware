#pragma once

#include "cansat_state.h"
#include "servo.h"

#include <stdint.h>

typedef struct
{
  servo_t *parachute;
  servo_t *fins;
  uint8_t initialized;
  uint8_t armed;
  uint8_t parachute_deployed;
  uint8_t fins_deployed;
} cansat_actuator_t;

int cansat_actuator_init(cansat_actuator_t *actuator,
                         servo_t *parachute,
                         servo_t *fins);
int cansat_actuator_arm(cansat_actuator_t *actuator);
int cansat_actuator_disarm(cansat_actuator_t *actuator);
int cansat_actuator_apply(cansat_actuator_t *actuator, uint32_t actions);
uint8_t cansat_actuator_is_armed(const cansat_actuator_t *actuator);
