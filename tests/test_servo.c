#include "test_support.h"
#include "tests.h"

#include "servo.h"

#include <string.h>

int test_servo_motion_api(void)
{
  TIM_HandleTypeDef tim;
  GPIO_TypeDef enable;
  servo_t servo;
  uint16_t pulse = 0U;
  memset(&tim, 0, sizeof(tim));
  memset(&enable, 0, sizeof(enable));
  memset(&servo, 0, sizeof(servo));

  TEST_ASSERT(servo_init(NULL, &tim, TIM_CHANNEL_1, &enable, 1U) == -1);
  TEST_ASSERT(servo_init(&servo, NULL, TIM_CHANNEL_1, &enable, 1U) == -1);
  TEST_ASSERT(servo_init(&servo, &tim, TIM_CHANNEL_1, NULL, 1U) == -1);
  TEST_ASSERT(servo_init(&servo, &tim, TIM_CHANNEL_1, &enable, 0U) == -1);
  TEST_ASSERT(servo_init(&servo, &tim, TIM_CHANNEL_1, &enable, 1U) == 0);
  TEST_ASSERT(servo.type == SERVO_TYPE_POSITIONAL);
  TEST_ASSERT(servo.min_pulse_us == SERVO_SG90_MIN_PULSE_US);
  TEST_ASSERT(servo.max_pulse_us == SERVO_SG90_MAX_PULSE_US);
  TEST_ASSERT(servo.max_angle_deg == SERVO_SG90_MAX_ANGLE_DEG);
  TEST_ASSERT(tim.compare[TIM_CHANNEL_1] == SERVO_CENTER_PULSE_US);

  TEST_ASSERT(servo_set_angle(&servo, 90.0f) == 0);
  TEST_ASSERT(servo_get_pulse_us(&servo, &pulse) == 0);
  TEST_ASSERT(pulse == 1450U);
  TEST_ASSERT(servo_set_angle(&servo, -10.0f) == 0);
  TEST_ASSERT(servo_get_pulse_us(&servo, &pulse) == 0);
  TEST_ASSERT(pulse == SERVO_SG90_MIN_PULSE_US);
  TEST_ASSERT(servo_set_angle(&servo, 200.0f) == 0);
  TEST_ASSERT(servo_get_pulse_us(&servo, &pulse) == 0);
  TEST_ASSERT(pulse == SERVO_SG90_MAX_PULSE_US);
  TEST_ASSERT(servo_set_angle(&servo, 180.0f) == 0);
  TEST_ASSERT(servo_get_pulse_us(&servo, &pulse) == 0);
  TEST_ASSERT(pulse == SERVO_SG90_MAX_PULSE_US);

  TEST_ASSERT(servo_set_pulse_us(&servo, 100U) == 0);
  TEST_ASSERT(servo_get_pulse_us(&servo, &pulse) == 0);
  TEST_ASSERT(pulse == SERVO_SG90_MIN_PULSE_US);
  TEST_ASSERT(servo_set_pulse_us(&servo, 3000U) == 0);
  TEST_ASSERT(servo_get_pulse_us(&servo, &pulse) == 0);
  TEST_ASSERT(pulse == SERVO_SG90_MAX_PULSE_US);
  TEST_ASSERT(servo_set_speed(&servo, 0.5f) == -1);

  TEST_ASSERT(servo_set_angle(NULL, 0.0f) == -1);
  TEST_ASSERT(servo_set_angle(&servo, 0.0f) == 0);
  TEST_ASSERT(servo_get_pulse_us(NULL, &pulse) == -1);
  TEST_ASSERT(servo_get_pulse_us(&servo, NULL) == -1);
  TEST_ASSERT(servo_set_pulse_us(NULL, 1500U) == -1);
  TEST_ASSERT(servo_enable(NULL) == -1);
  TEST_ASSERT(servo_disable(NULL) == -1);
  TEST_ASSERT(servo_set_speed(NULL, 0.0f) == -1);

  TEST_ASSERT(servo_configure_positional(NULL, 900U, 2100U, 120.0f) == -1);
  TEST_ASSERT(servo_configure_positional(&servo, 0U, 2100U, 120.0f) == -1);
  TEST_ASSERT(servo_configure_positional(&servo, 900U, 900U, 120.0f) == -1);
  TEST_ASSERT(servo_configure_positional(&servo, 900U, 2100U, 0.0f) == -1);
  TEST_ASSERT(servo_configure_positional(&servo, 900U, 2100U, 120.0f) == 0);
  TEST_ASSERT(servo_set_angle(&servo, 60.0f) == 0);
  TEST_ASSERT(servo_get_pulse_us(&servo, &pulse) == 0);
  TEST_ASSERT(pulse == 1500U);

  TEST_ASSERT(servo_configure_continuous(NULL, 1000U, 2000U, 1500U) == -1);
  TEST_ASSERT(servo_configure_continuous(&servo, 0U, 2000U, 1500U) == -1);
  TEST_ASSERT(servo_configure_continuous(&servo, 1000U, 1000U, 1500U) == -1);
  TEST_ASSERT(servo_configure_continuous(&servo, 1000U, 2000U, 900U) == -1);
  TEST_ASSERT(servo_configure_continuous(&servo, 1000U, 2000U, 2100U) == -1);
  TEST_ASSERT(servo_configure_continuous(&servo, 1000U, 2000U, 1500U) == 0);
  TEST_ASSERT(servo.type == SERVO_TYPE_CONTINUOUS);
  TEST_ASSERT(tim.compare[TIM_CHANNEL_1] == 1500U);
  TEST_ASSERT(servo_set_angle(&servo, 0.0f) == -1);

  TEST_ASSERT(servo_set_speed(&servo, 0.0f) == 0);
  TEST_ASSERT(servo_get_pulse_us(&servo, &pulse) == 0);
  TEST_ASSERT(pulse == 1500U);
  TEST_ASSERT(servo_set_speed(&servo, 0.5f) == 0);
  TEST_ASSERT(servo_get_pulse_us(&servo, &pulse) == 0);
  TEST_ASSERT(pulse == 1750U);
  TEST_ASSERT(servo_set_speed(&servo, 1.0f) == 0);
  TEST_ASSERT(servo_get_pulse_us(&servo, &pulse) == 0);
  TEST_ASSERT(pulse == 2000U);
  TEST_ASSERT(servo_set_speed(&servo, 5.0f) == 0);
  TEST_ASSERT(servo_get_pulse_us(&servo, &pulse) == 0);
  TEST_ASSERT(pulse == 2000U);
  TEST_ASSERT(servo_set_speed(&servo, -0.5f) == 0);
  TEST_ASSERT(servo_get_pulse_us(&servo, &pulse) == 0);
  TEST_ASSERT(pulse == 1250U);
  TEST_ASSERT(servo_set_speed(&servo, -1.0f) == 0);
  TEST_ASSERT(servo_get_pulse_us(&servo, &pulse) == 0);
  TEST_ASSERT(pulse == 1000U);
  TEST_ASSERT(servo_set_speed(&servo, -5.0f) == 0);
  TEST_ASSERT(servo_get_pulse_us(&servo, &pulse) == 0);
  TEST_ASSERT(pulse == 1000U);

  TEST_ASSERT(servo_enable(&servo) == 0);
  TEST_ASSERT(servo.enabled == 1U);
  TEST_ASSERT(servo_disable(&servo) == 0);
  TEST_ASSERT(servo.enabled == 0U);

  return 0;
}
