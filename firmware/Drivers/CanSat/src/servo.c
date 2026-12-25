#include "servo.h"

#include <stddef.h>

static uint32_t angle_to_pulse(const servo_t *dev, float angle_deg)
{
  if (angle_deg < 0.0f)
  {
    angle_deg = 0.0f;
  }
  if (angle_deg > dev->max_angle_deg)
  {
    angle_deg = dev->max_angle_deg;
  }

  float span = (float)(dev->max_pulse_us - dev->min_pulse_us);
  return (uint32_t)((float)dev->min_pulse_us +
                    (angle_deg / dev->max_angle_deg) * span + 0.5f);
}

int servo_init(servo_t *dev,
               TIM_HandleTypeDef *tim,
               uint32_t channel,
               GPIO_TypeDef *enable_port,
               uint16_t enable_pin)
{
  if ((dev == NULL) || (tim == NULL) || (enable_port == NULL) || (enable_pin == 0U))
  {
    return -1;
  }

  dev->tim = tim;
  dev->channel = channel;
  dev->enable_port = enable_port;
  dev->enable_pin = enable_pin;
  dev->type = SERVO_TYPE_POSITIONAL;
  dev->min_pulse_us = SERVO_SG90_MIN_PULSE_US;
  dev->max_pulse_us = SERVO_SG90_MAX_PULSE_US;
  dev->stop_pulse_us = SERVO_CENTER_PULSE_US;
  dev->max_angle_deg = SERVO_SG90_MAX_ANGLE_DEG;
  dev->enabled = 0U;

  HAL_GPIO_WritePin(dev->enable_port, dev->enable_pin, GPIO_PIN_RESET);
  __HAL_TIM_SET_COMPARE(dev->tim, dev->channel, SERVO_CENTER_PULSE_US);

  return 0;
}

int servo_configure_positional(servo_t *dev,
                               uint16_t min_pulse_us,
                               uint16_t max_pulse_us,
                               float max_angle_deg)
{
  if ((dev == NULL) || (min_pulse_us == 0U) ||
      (max_pulse_us <= min_pulse_us) || (max_angle_deg <= 0.0f))
  {
    return -1;
  }

  dev->type = SERVO_TYPE_POSITIONAL;
  dev->min_pulse_us = min_pulse_us;
  dev->max_pulse_us = max_pulse_us;
  dev->max_angle_deg = max_angle_deg;
  return 0;
}

int servo_configure_continuous(servo_t *dev,
                               uint16_t min_pulse_us,
                               uint16_t max_pulse_us,
                               uint16_t stop_pulse_us)
{
  if ((dev == NULL) || (min_pulse_us == 0U) ||
      (max_pulse_us <= min_pulse_us) ||
      (stop_pulse_us < min_pulse_us) || (stop_pulse_us > max_pulse_us))
  {
    return -1;
  }

  dev->type = SERVO_TYPE_CONTINUOUS;
  dev->min_pulse_us = min_pulse_us;
  dev->max_pulse_us = max_pulse_us;
  dev->stop_pulse_us = stop_pulse_us;
  __HAL_TIM_SET_COMPARE(dev->tim, dev->channel, stop_pulse_us);
  return 0;
}

int servo_enable(servo_t *dev)
{
  if ((dev == NULL) || (dev->tim == NULL))
  {
    return -1;
  }

  if (HAL_TIM_PWM_Start(dev->tim, dev->channel) != HAL_OK)
  {
    return -1;
  }
  HAL_GPIO_WritePin(dev->enable_port, dev->enable_pin, GPIO_PIN_SET);
  dev->enabled = 1U;
  return 0;
}

int servo_disable(servo_t *dev)
{
  if ((dev == NULL) || (dev->tim == NULL))
  {
    return -1;
  }

  HAL_GPIO_WritePin(dev->enable_port, dev->enable_pin, GPIO_PIN_RESET);
  (void)HAL_TIM_PWM_Stop(dev->tim, dev->channel);
  dev->enabled = 0U;
  return 0;
}

int servo_set_pulse_us(servo_t *dev, uint16_t pulse_us)
{
  if ((dev == NULL) || (dev->tim == NULL))
  {
    return -1;
  }
  if (pulse_us < dev->min_pulse_us)
  {
    pulse_us = dev->min_pulse_us;
  }
  if (pulse_us > dev->max_pulse_us)
  {
    pulse_us = dev->max_pulse_us;
  }

  __HAL_TIM_SET_COMPARE(dev->tim, dev->channel, pulse_us);
  return 0;
}

int servo_set_angle(servo_t *dev, float angle_deg)
{
  if ((dev == NULL) || (dev->tim == NULL) ||
      (dev->type != SERVO_TYPE_POSITIONAL))
  {
    return -1;
  }

  __HAL_TIM_SET_COMPARE(dev->tim, dev->channel,
                        angle_to_pulse(dev, angle_deg));
  return 0;
}

int servo_set_speed(servo_t *dev, float speed)
{
  if ((dev == NULL) || (dev->tim == NULL) ||
      (dev->type != SERVO_TYPE_CONTINUOUS))
  {
    return -1;
  }
  if (speed > 1.0f)
  {
    speed = 1.0f;
  }
  if (speed < -1.0f)
  {
    speed = -1.0f;
  }

  float pulse = (float)dev->stop_pulse_us;
  if (speed > 0.0f)
  {
    pulse += speed * (float)(dev->max_pulse_us - dev->stop_pulse_us);
  }
  else if (speed < 0.0f)
  {
    pulse += speed * (float)(dev->stop_pulse_us - dev->min_pulse_us);
  }

  if (pulse < (float)dev->min_pulse_us)
  {
    pulse = (float)dev->min_pulse_us;
  }
  if (pulse > (float)dev->max_pulse_us)
  {
    pulse = (float)dev->max_pulse_us;
  }

  __HAL_TIM_SET_COMPARE(dev->tim, dev->channel, (uint32_t)(pulse + 0.5f));
  return 0;
}

int servo_get_pulse_us(servo_t *dev, uint16_t *pulse_us)
{
  if ((dev == NULL) || (pulse_us == NULL) || (dev->tim == NULL))
  {
    return -1;
  }

  uint32_t compare = __HAL_TIM_GET_COMPARE(dev->tim, dev->channel);
  *pulse_us = (compare > 0xFFFFU) ? 0xFFFFU : (uint16_t)compare;
  return 0;
}
