#pragma once

#include "stm32g4xx_hal.h"

#include <stdint.h>

typedef enum
{
  SERVO_TYPE_POSITIONAL = 0U,
  SERVO_TYPE_CONTINUOUS = 1U
} servo_type_t;

typedef struct
{
  TIM_HandleTypeDef *tim;
  uint32_t channel;
  GPIO_TypeDef *enable_port;
  uint16_t enable_pin;
  servo_type_t type;
  uint16_t min_pulse_us;
  uint16_t max_pulse_us;
  uint16_t stop_pulse_us;
  float max_angle_deg;
  uint8_t enabled;
} servo_t;

#define SERVO_SG90_MIN_PULSE_US   500U
#define SERVO_SG90_MAX_PULSE_US   2400U
#define SERVO_SG90_MAX_ANGLE_DEG  180.0f
#define SERVO_FS90R_MIN_PULSE_US  700U
#define SERVO_FS90R_MAX_PULSE_US  2300U
#define SERVO_FS90R_STOP_PULSE_US 1500U
#define SERVO_CENTER_PULSE_US     1500U

int servo_init(servo_t *dev,
               TIM_HandleTypeDef *tim,
               uint32_t channel,
               GPIO_TypeDef *enable_port,
               uint16_t enable_pin);
int servo_configure_positional(servo_t *dev,
                               uint16_t min_pulse_us,
                               uint16_t max_pulse_us,
                               float max_angle_deg);
int servo_configure_continuous(servo_t *dev,
                               uint16_t min_pulse_us,
                               uint16_t max_pulse_us,
                               uint16_t stop_pulse_us);
int servo_enable(servo_t *dev);
int servo_disable(servo_t *dev);
int servo_set_pulse_us(servo_t *dev, uint16_t pulse_us);
int servo_set_angle(servo_t *dev, float angle_deg);
int servo_set_speed(servo_t *dev, float speed);
