#include "test_support.h"
#include "tests.h"

#include "cansat_actuator.h"
#include "cansat_app.h"
#include "cansat_init_failure.h"
#include "cansat_state.h"
#include "cansat_telemetry_format.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static void init_servo(servo_t *servo,
                       TIM_HandleTypeDef *tim,
                       uint32_t channel,
                       GPIO_TypeDef *gpio)
{
  (void)servo_init(servo, tim, channel, gpio, 1U);
  (void)servo_configure_positional(servo, SERVO_SG90_MIN_PULSE_US,
                                   SERVO_SG90_MAX_PULSE_US,
                                   SERVO_SG90_MAX_ANGLE_DEG);
}

int test_actuator_safe_arming(void)
{
  TIM_HandleTypeDef tim;
  GPIO_TypeDef gpio;
  servo_t parachute;
  servo_t fins;
  cansat_actuator_t actuator;
  uint16_t pulse = 0U;

  memset(&tim, 0, sizeof(tim));
  memset(&gpio, 0, sizeof(gpio));
  memset(&parachute, 0, sizeof(parachute));
  memset(&fins, 0, sizeof(fins));
  memset(&actuator, 0, sizeof(actuator));

  init_servo(&parachute, &tim, TIM_CHANNEL_1, &gpio);
  init_servo(&fins, &tim, TIM_CHANNEL_3, &gpio);

  TEST_ASSERT(cansat_actuator_init(NULL, &parachute, &fins) == -1);
  TEST_ASSERT(cansat_actuator_init(&actuator, NULL, &fins) == -1);
  TEST_ASSERT(cansat_actuator_init(&actuator, &parachute, NULL) == -1);
  TEST_ASSERT(cansat_actuator_init(&actuator, &parachute, &fins) == 0);
  TEST_ASSERT(cansat_actuator_is_armed(&actuator) == 0U);
  TEST_ASSERT(cansat_actuator_is_armed(NULL) == 0U);
  TEST_ASSERT(parachute.enabled == 0U);
  TEST_ASSERT(fins.enabled == 0U);
  TEST_ASSERT(servo_get_pulse_us(&parachute, &pulse) == 0);
  TEST_ASSERT(pulse == SERVO_CENTER_PULSE_US);

  TEST_ASSERT(cansat_actuator_apply(&actuator,
                                    CANSAT_ACTION_DEPLOY_PARACHUTE) == 0);
  TEST_ASSERT(parachute.enabled == 0U);
  TEST_ASSERT(servo_get_pulse_us(&parachute, &pulse) == 0);
  TEST_ASSERT(pulse == SERVO_CENTER_PULSE_US);
  TEST_ASSERT(cansat_actuator_apply(&actuator, 0x80U) == -1);
  TEST_ASSERT(cansat_actuator_apply(NULL, CANSAT_ACTION_NONE) == -1);
  TEST_ASSERT(cansat_actuator_arm(NULL) == -1);
  TEST_ASSERT(cansat_actuator_disarm(NULL) == -1);

  TEST_ASSERT(cansat_actuator_arm(&actuator) == 0);
  TEST_ASSERT(cansat_actuator_is_armed(&actuator) == 1U);
  TEST_ASSERT(parachute.enabled == 0U);
  TEST_ASSERT(fins.enabled == 0U);

  TEST_ASSERT(cansat_actuator_apply(&actuator,
                                    CANSAT_ACTION_DEPLOY_PARACHUTE) == 0);
  TEST_ASSERT(parachute.enabled == 1U);
  TEST_ASSERT(fins.enabled == 0U);
  TEST_ASSERT(servo_get_pulse_us(&parachute, &pulse) == 0);
  TEST_ASSERT(pulse == parachute.max_pulse_us);
  TEST_ASSERT(cansat_actuator_apply(&actuator,
                                    CANSAT_ACTION_DEPLOY_PARACHUTE) == 0);
  TEST_ASSERT(servo_get_pulse_us(&parachute, &pulse) == 0);
  TEST_ASSERT(pulse == parachute.max_pulse_us);

  TEST_ASSERT(cansat_actuator_apply(&actuator,
                                    CANSAT_ACTION_DEPLOY_FINS) == 0);
  TEST_ASSERT(fins.enabled == 1U);
  TEST_ASSERT(servo_get_pulse_us(&fins, &pulse) == 0);
  TEST_ASSERT(pulse == fins.max_pulse_us);

  TEST_ASSERT(cansat_actuator_disarm(&actuator) == 0);
  TEST_ASSERT(cansat_actuator_is_armed(&actuator) == 0U);
  TEST_ASSERT(parachute.enabled == 0U);
  TEST_ASSERT(fins.enabled == 0U);
  TEST_ASSERT(cansat_actuator_apply(&actuator,
                                    CANSAT_ACTION_DEPLOY_FINS) == 0);
  TEST_ASSERT(fins.enabled == 0U);

  TEST_ASSERT(cansat_actuator_arm(&actuator) == 0);
  fake_hal.pwm_start_fail = 1U;
  TEST_ASSERT(cansat_actuator_apply(&actuator,
                                    CANSAT_ACTION_DEPLOY_PARACHUTE) == -1);
  TEST_ASSERT(parachute.enabled == 0U);
  fake_hal.pwm_start_fail = 0U;

  TEST_ASSERT(cansat_state_actions(CANSAT_STATE_INIT) ==
              (uint32_t)CANSAT_ACTION_NONE);
  TEST_ASSERT(cansat_state_actions(CANSAT_STATE_ASCENT) ==
              (uint32_t)CANSAT_ACTION_NONE);
  TEST_ASSERT(cansat_state_actions(CANSAT_STATE_DESCENT) ==
              (uint32_t)CANSAT_ACTION_DEPLOY_PARACHUTE);
  TEST_ASSERT(cansat_state_actions(CANSAT_STATE_LANDING) ==
              (uint32_t)CANSAT_ACTION_DEPLOY_FINS);
  return 0;
}

static int init_app(cansat_app_t *app,
                    I2C_HandleTypeDef *i2c1,
                    SPI_HandleTypeDef *spi1,
                    SPI_HandleTypeDef *spi2,
                    SPI_HandleTypeDef *spi3,
                    UART_HandleTypeDef *usart1,
                    TIM_HandleTypeDef *tim2)
{
  memset(app, 0, sizeof(*app));
  return cansat_app_init(app, i2c1, spi1, spi2, spi3, usart1, tim2);
}

int test_app_init_and_diagnostics(void)
{
  cansat_app_t app;
  I2C_HandleTypeDef i2c1;
  SPI_HandleTypeDef spi1;
  SPI_HandleTypeDef spi2;
  SPI_HandleTypeDef spi3;
  UART_HandleTypeDef usart1;
  TIM_HandleTypeDef tim2;
  memset(&i2c1, 0, sizeof(i2c1));
  memset(&spi1, 0, sizeof(spi1));
  memset(&spi2, 0, sizeof(spi2));
  memset(&spi3, 0, sizeof(spi3));
  memset(&usart1, 0, sizeof(usart1));
  memset(&tim2, 0, sizeof(tim2));

  TEST_ASSERT(cansat_app_init(NULL, &i2c1, &spi1, &spi2, &spi3,
                              &usart1, &tim2) == -1);
  TEST_ASSERT(init_app(&app, &i2c1, &spi1, &spi2, &spi3,
                       &usart1, &tim2) == 0);
  TEST_ASSERT(app.init_result == 0);
  TEST_ASSERT(app.state_machine.state == CANSAT_STATE_ASCENT);
  TEST_ASSERT(cansat_actuator_is_armed(&app.actuator) == 0U);
  TEST_ASSERT(app.devices.servo1.enabled == 0U);
  TEST_ASSERT(app.devices.servo2.enabled == 0U);
  TEST_ASSERT(cansat_app_arm(&app) == 0);
  TEST_ASSERT(cansat_actuator_is_armed(&app.actuator) == 1U);
  TEST_ASSERT(cansat_app_disarm(&app) == 0);
  TEST_ASSERT(cansat_actuator_is_armed(&app.actuator) == 0U);
  TEST_ASSERT(cansat_app_arm(NULL) == -1);
  TEST_ASSERT(cansat_app_disarm(NULL) == -1);

  fake_hal_reset();
  fake_devices_reset();
  fake_hal.tick = 1234U;
  fake_devices_init_status.bmp581 = 5;
  TEST_ASSERT(init_app(&app, &i2c1, &spi1, &spi2, &spi3,
                       &usart1, &tim2) == -1);
  TEST_ASSERT(app.init_result != 0);
  TEST_ASSERT(cansat_app_arm(&app) == -1);
  TEST_ASSERT(cansat_telemetry_queue_count(&app.telemetry_queue) == 1U);
  TEST_ASSERT(fake_sd_write_count == 1U);
  cansat_telemetry_event_t stored;
  memcpy(&stored, fake_sd_memory[CANSAT_SD_EVENT_LOG_START_LBA],
         sizeof(stored));
  TEST_ASSERT(stored.type == CANSAT_TELEMETRY_INIT_FAILURE);
  TEST_ASSERT(stored.device == CANSAT_DEVICE_BMP581);
  TEST_ASSERT(stored.status == 5U);
  TEST_ASSERT(stored.timestamp_ms == fake_hal.tick);
  uint32_t event_time = stored.timestamp_ms;

  app.last_telemetry_ms = fake_hal.tick;
  app.last_sample_ms = fake_hal.tick;
  cansat_app_update(&app);
  TEST_ASSERT(cansat_telemetry_queue_count(&app.telemetry_queue) == 0U);
  TEST_ASSERT(fake_hal.last_tx_len > 0U);
  char packet[CANSAT_TX_PACKET_SIZE + 1U];
  memcpy(packet, fake_hal.last_tx, fake_hal.last_tx_len);
  packet[fake_hal.last_tx_len] = '\0';
  TEST_ASSERT(strstr(packet, "\"type\":1") != NULL);
  TEST_ASSERT(strstr(packet, "\"device\":2") != NULL);
  TEST_ASSERT(strstr(packet, "\"status\":5") != NULL);
  char expected_time[40];
  snprintf(expected_time, sizeof(expected_time), "\"t_ms\":%u", event_time);
  TEST_ASSERT(strstr(packet, expected_time) != NULL);

  fake_hal_reset();
  fake_devices_reset();
  fake_ground_cal_result = -1;
  fake_sensors.bme_start_result = -1;
  TEST_ASSERT(init_app(&app, &i2c1, &spi1, &spi2, &spi3,
                       &usart1, &tim2) == -1);
  TEST_ASSERT(cansat_telemetry_queue_count(&app.telemetry_queue) == 2U);
  cansat_telemetry_event_t event;
  TEST_ASSERT(cansat_telemetry_queue_pop(&app.telemetry_queue,
                                         &event) == 0);
  TEST_ASSERT(event.type == CANSAT_TELEMETRY_INIT_FAILURE);
  TEST_ASSERT(event.device == CANSAT_DEVICE_GROUND_CAL);
  TEST_ASSERT(cansat_telemetry_queue_pop(&app.telemetry_queue,
                                         &event) == 0);
  TEST_ASSERT(event.device == CANSAT_DEVICE_BME688);
  return 0;
}

int test_app_actions_and_runtime_failures(void)
{
  cansat_app_t app;
  I2C_HandleTypeDef i2c1;
  SPI_HandleTypeDef spi1;
  SPI_HandleTypeDef spi2;
  SPI_HandleTypeDef spi3;
  UART_HandleTypeDef usart1;
  TIM_HandleTypeDef tim2;
  memset(&i2c1, 0, sizeof(i2c1));
  memset(&spi1, 0, sizeof(spi1));
  memset(&spi2, 0, sizeof(spi2));
  memset(&spi3, 0, sizeof(spi3));
  memset(&usart1, 0, sizeof(usart1));
  memset(&tim2, 0, sizeof(tim2));

  TEST_ASSERT(init_app(&app, &i2c1, &spi1, &spi2, &spi3,
                       &usart1, &tim2) == 0);
  app.state_machine.state = CANSAT_STATE_DESCENT;
  fake_hal.tick = 100U;
  cansat_app_update(&app);
  TEST_ASSERT(app.devices.servo1.enabled == 0U);
  TEST_ASSERT(app.devices.servo2.enabled == 0U);

  TEST_ASSERT(cansat_app_arm(&app) == 0);
  app.state_machine.state = CANSAT_STATE_DESCENT;
  app.last_sample_ms = 0U;
  fake_hal.tick = 200U;
  cansat_app_update(&app);
  TEST_ASSERT(app.devices.servo1.enabled == 1U);
  TEST_ASSERT(app.devices.servo2.enabled == 0U);
  uint16_t pulse = 0U;
  TEST_ASSERT(servo_get_pulse_us(&app.devices.servo1, &pulse) == 0);
  TEST_ASSERT(pulse == app.devices.servo1.max_pulse_us);

  app.state_machine.state = CANSAT_STATE_LANDING;
  app.last_sample_ms = 0U;
  fake_hal.tick = 300U;
  cansat_app_update(&app);
  TEST_ASSERT(app.devices.servo2.enabled == 1U);
  TEST_ASSERT(servo_get_pulse_us(&app.devices.servo2, &pulse) == 0);
  TEST_ASSERT(pulse == app.devices.servo2.max_pulse_us);

  TEST_ASSERT(cansat_app_disarm(&app) == 0);
  TEST_ASSERT(app.devices.servo1.enabled == 0U);
  TEST_ASSERT(app.devices.servo2.enabled == 0U);

  fake_hal_reset();
  fake_devices_reset();
  TEST_ASSERT(init_app(&app, &i2c1, &spi1, &spi2, &spi3,
                       &usart1, &tim2) == 0);
  cansat_telemetry_event_t event;
  memset(&event, 0, sizeof(event));
  event.timestamp_ms = 777U;
  event.type = CANSAT_TELEMETRY_RUNTIME_FAILURE;
  event.device = CANSAT_DEVICE_ACTUATOR;
  event.status = 0xFFU;
  event.detail = 0x55AAU;
  TEST_ASSERT(cansat_telemetry_queue_push(&app.telemetry_queue,
                                          &event) == 0);
  fake_hal.tick = 50U;
  app.last_sample_ms = 0U;
  app.last_telemetry_ms = 0U;
  cansat_app_update(&app);
  TEST_ASSERT(cansat_telemetry_queue_count(&app.telemetry_queue) == 0U);
  char packet[CANSAT_TX_PACKET_SIZE + 1U];
  TEST_ASSERT(fake_hal.last_tx_len > 0U);
  memcpy(packet, fake_hal.last_tx, fake_hal.last_tx_len);
  packet[fake_hal.last_tx_len] = '\0';
  TEST_ASSERT(strstr(packet, "\"t_ms\":777") != NULL);
  TEST_ASSERT(strstr(packet, "\"type\":2") != NULL);
  TEST_ASSERT(strstr(packet, "\"status\":255") != NULL);
  TEST_ASSERT(strstr(packet, "\"detail\":21930") != NULL);

  fake_hal_reset();
  fake_devices_reset();
  TEST_ASSERT(init_app(&app, &i2c1, &spi1, &spi2, &spi3,
                       &usart1, &tim2) == 0);
  fake_sd_write_result = -1;
  app.init_status.radio = 1;
  const uint8_t dummy[2] = {1U, 2U};
  for (uint16_t i = 0U; i < CANSAT_TX_QUEUE_SIZE; i++)
  {
    TEST_ASSERT(cansat_tx_queue_push(&app.tx_queue, dummy, 2U) == 0);
  }
  fake_hal.tick = 1500U;
  app.last_sample_ms = 0U;
  app.last_telemetry_ms = 0U;
  cansat_app_update(&app);
  uint16_t failures_logged = cansat_telemetry_queue_count(&app.telemetry_queue);
  bool saw_sd_failure = false;
  bool saw_tx_failure = false;
  for (uint16_t i = 0U; i < failures_logged; i++)
  {
    TEST_ASSERT(cansat_telemetry_queue_pop(&app.telemetry_queue,
                                           &event) == 0);
    TEST_ASSERT(event.type == CANSAT_TELEMETRY_RUNTIME_FAILURE);
    if ((event.device == CANSAT_DEVICE_SDCARD) && (event.status == 0xFFU))
    {
      saw_sd_failure = true;
    }
    if ((event.device == CANSAT_DEVICE_TELEMETRY) && (event.status == 0xFFU))
    {
      saw_tx_failure = true;
    }
  }
  TEST_ASSERT(saw_sd_failure);
  TEST_ASSERT(saw_tx_failure);

  fake_devices_reset();
  cansat_tx_queue_t queue;
  cansat_tx_queue_init(&queue);
  event.timestamp_ms = 1U;
  event.type = CANSAT_TELEMETRY_RUNTIME_FAILURE;
  event.device = CANSAT_DEVICE_RADIO;
  event.status = 1U;
  event.detail = 0U;
  TEST_ASSERT(cansat_telemetry_enqueue_event(&queue, &event) == 0);
  TEST_ASSERT(cansat_tx_queue_count(&queue) == 1U);
  TEST_ASSERT(cansat_telemetry_enqueue_event(NULL, &event) == -1);
  TEST_ASSERT(cansat_telemetry_enqueue_event(&queue, NULL) == -1);
  return 0;
}

/* Gas sampling runs while the can is coming down and on the ground, and
 * stops on the way up. Its readings reach the flight frame and its failures
 * are logged like any other sensor failure. */
int test_app_gas_sampling_follows_state(void)
{
  cansat_app_t app;
  I2C_HandleTypeDef i2c1;
  SPI_HandleTypeDef spi1;
  SPI_HandleTypeDef spi2;
  SPI_HandleTypeDef spi3;
  UART_HandleTypeDef usart1;
  TIM_HandleTypeDef tim2;
  cansat_telemetry_event_t event;

  memset(&i2c1, 0, sizeof(i2c1));
  memset(&spi1, 0, sizeof(spi1));
  memset(&spi2, 0, sizeof(spi2));
  memset(&spi3, 0, sizeof(spi3));
  memset(&usart1, 0, sizeof(usart1));
  memset(&tim2, 0, sizeof(tim2));
  TEST_ASSERT(init_app(&app, &i2c1, &spi1, &spi2, &spi3, &usart1, &tim2) == 0);
  TEST_ASSERT(app.state_machine.state == CANSAT_STATE_ASCENT);
  TEST_ASSERT(app.devices.gas.active == 0U);

  fake_hal.tick = 100U;
  cansat_app_update(&app);
  TEST_ASSERT(app.devices.gas.active == 0U);
  TEST_ASSERT(fake_sensors.bme_scan_start_calls == 0U);
  TEST_ASSERT(fake_sensors.bme_sleep_calls == 0U);

  app.state_machine.state = CANSAT_STATE_DESCENT;
  fake_hal.tick = 200U;
  cansat_app_update(&app);
  TEST_ASSERT(app.devices.gas.active == 1U);
#if CANSAT_BSEC_AVAILABLE
  TEST_ASSERT(app.devices.gas.mode == CANSAT_GAS_MODE_BSEC);
#else
  TEST_ASSERT(app.devices.gas.mode == CANSAT_GAS_MODE_SCAN);
  TEST_ASSERT(fake_sensors.bme_scan_start_calls == 1U);
#endif
  TEST_ASSERT(cansat_telemetry_queue_count(&app.telemetry_queue) == 0U);
  /* The BME688 row of the frame before the pipeline started is empty. */
  TEST_ASSERT((app.flight_frame.valid_mask & CANSAT_FRAME_BME688_VALID) == 0U);

  /* A completed heater step reaches the frame that is logged. */
  fake_sensors.bme_scan = fake_sensors.bme;
  fake_sensors.bme_scan_step = 3U;
  fake_sensors.bme_scan_ready = 1U;
#if CANSAT_BSEC_AVAILABLE
  /* Air-quality mode reads forced measurements instead of the scan. */
  fake_sensors.bme_start_result = 0;
  fake_sensors.bme_result = 1;
  fake_sensors.bme.heater_step = 0U;
#endif
#if CANSAT_BSEC_AVAILABLE
  /* BSEC's first measurement is triggered on the first poll and read when
   * its 1000 ms of heating are over. */
  fake_hal.tick = 1200U;
  cansat_app_update(&app);
  TEST_ASSERT((app.flight_frame.valid_mask & CANSAT_FRAME_BME688_VALID) == 0U);
  fake_hal.tick = 2300U;
  cansat_app_update(&app);
#else
  fake_hal.tick = 1200U;
  cansat_app_update(&app);
#endif
  TEST_ASSERT((app.flight_frame.valid_mask & CANSAT_FRAME_BME688_VALID) != 0U);
  TEST_ASSERT(app.flight_frame.bme688.rh_pct == 45.0f);
#if CANSAT_BSEC_AVAILABLE
  TEST_ASSERT(fake_bsec.steps_calls == 1U);
  TEST_ASSERT(app.flight_frame.gas_heater_temp_c == 380U);
#else
  TEST_ASSERT(app.flight_frame.bme688.heater_step == 3U);
  TEST_ASSERT(app.flight_frame.gas_heater_temp_c == 100U);
#endif

  /* Back in ascent the heater is switched off. */
  app.state_machine.state = CANSAT_STATE_ASCENT;
  fake_hal.tick = 2400U;
  cansat_app_update(&app);
  TEST_ASSERT(app.devices.gas.active == 0U);
  TEST_ASSERT(fake_sensors.bme_sleep_calls == 1U);

  app.state_machine.state = CANSAT_STATE_LANDING;
  fake_hal.tick = 2500U;
  cansat_app_update(&app);
  TEST_ASSERT(app.devices.gas.active == 1U);
  TEST_ASSERT(cansat_telemetry_queue_count(&app.telemetry_queue) == 0U);

  /* A sensor read that fails is reported as a BME688 runtime failure. With
   * the radio marked failed the failure events stay in the queue. */
  app.init_status.radio = 1;
  fake_sensors.bme_scan_result = -1;
  fake_sensors.bme_result = -1;
#if CANSAT_BSEC_AVAILABLE
  fake_hal.tick = 4200U;
  cansat_app_update(&app);
  TEST_ASSERT(cansat_telemetry_queue_count(&app.telemetry_queue) == 0U);
  fake_hal.tick = 5300U;
  cansat_app_update(&app);
#else
  fake_hal.tick = 2600U;
  cansat_app_update(&app);
#endif
  TEST_ASSERT(cansat_telemetry_queue_count(&app.telemetry_queue) == 1U);
  TEST_ASSERT(cansat_telemetry_queue_pop(&app.telemetry_queue, &event) == 0);
  TEST_ASSERT(event.type == CANSAT_TELEMETRY_RUNTIME_FAILURE);
  TEST_ASSERT(event.device == CANSAT_DEVICE_BME688);
  TEST_ASSERT(event.status == CANSAT_GAS_ERROR_READ);
  TEST_ASSERT(cansat_telemetry_queue_count(&app.telemetry_queue) == 0U);
  fake_sensors.bme_scan_result = 0;
  fake_sensors.bme_result = 1;
  app.init_status.radio = 0;

  /* A pipeline that cannot start is a failure of the same device. */
  fake_devices_reset();
  TEST_ASSERT(init_app(&app, &i2c1, &spi1, &spi2, &spi3, &usart1, &tim2) == 0);
#if CANSAT_BSEC_AVAILABLE
  fake_bsec.config_result = BSEC_E_CONFIG_EMPTY;
#endif
  fake_sensors.bme_scan_start_result = -1;
  app.init_status.radio = 1;
  app.state_machine.state = CANSAT_STATE_DESCENT;
  fake_hal.tick = 100U;
  cansat_app_update(&app);
  TEST_ASSERT(app.devices.gas.active == 0U);
  TEST_ASSERT(cansat_telemetry_queue_count(&app.telemetry_queue) >= 1U);
  TEST_ASSERT(cansat_telemetry_queue_pop(&app.telemetry_queue, &event) == 0);
  TEST_ASSERT(event.type == CANSAT_TELEMETRY_RUNTIME_FAILURE);
  TEST_ASSERT(event.device == CANSAT_DEVICE_BME688);
  TEST_ASSERT(event.status == 0xFFU);
#if CANSAT_BSEC_AVAILABLE
  /* The library's refusal is reported separately. */
  TEST_ASSERT(cansat_telemetry_queue_count(&app.telemetry_queue) == 1U);
  TEST_ASSERT(cansat_telemetry_queue_pop(&app.telemetry_queue, &event) == 0);
  TEST_ASSERT(event.device == CANSAT_DEVICE_BME688);
  TEST_ASSERT(event.status == CANSAT_GAS_ERROR_BSEC);
#else
  TEST_ASSERT(cansat_telemetry_queue_count(&app.telemetry_queue) == 0U);
#endif
  return 0;
}
