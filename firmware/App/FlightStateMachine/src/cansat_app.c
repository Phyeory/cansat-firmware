#include "cansat_app.h"
#include "cansat_state.h"

#include "cansat_init_failure.h"
#include "cansat_telemetry_format.h"
#include "stm32g4xx_hal.h"

#include <stddef.h>
#include <string.h>

static void report_runtime_failure(cansat_app_t *app,
                                   cansat_device_id_t device,
                                   int result)
{
  if ((app == NULL) || (result == 0))
  {
    return;
  }
  (void)cansat_log_runtime_failure(&app->telemetry_queue,
                                   &app->sd_log,
                                   device,
                                   (uint8_t)result);
}

static void report_sd_runtime_failure(cansat_app_t *app,
                                      cansat_device_id_t device,
                                      int result)
{
  if ((app == NULL) || (result == 0) || (app->init_status.sdcard != 0))
  {
    return;
  }
  (void)cansat_log_sd_event(&app->sd_log,
                            CANSAT_TELEMETRY_RUNTIME_FAILURE,
                            device,
                            (uint8_t)result);
}

static void transmit_packet(cansat_app_t *app,
                            const uint8_t *data,
                            uint16_t len)
{
  if (radio_send(&app->devices.radio, data, len) != 0)
  {
    (void)cansat_log_sd_event(&app->sd_log,
                              CANSAT_TELEMETRY_RUNTIME_FAILURE,
                              CANSAT_DEVICE_RADIO,
                              (uint8_t)-1);
  }
}

static void service_radio(cansat_app_t *app)
{
  if ((app == NULL) || (app->init_status.radio != 0))
  {
    return;
  }

  cansat_telemetry_event_t event;
  while (cansat_telemetry_queue_pop(&app->telemetry_queue, &event) == 0)
  {
    uint8_t payload[CANSAT_TX_PACKET_SIZE];
    uint16_t len = 0U;
    if (cansat_telemetry_event_to_json(&event, (char *)payload,
                                       (uint16_t)sizeof(payload),
                                       &len) != 0)
    {
      report_sd_runtime_failure(app, CANSAT_DEVICE_TELEMETRY, -1);
      continue;
    }
    transmit_packet(app, payload, len);
  }

  cansat_tx_packet_t packet;
  while (cansat_tx_queue_pop(&app->tx_queue, &packet) == 0)
  {
    transmit_packet(app, packet.data, packet.len);
  }
}

int cansat_app_init(cansat_app_t *app,
                    I2C_HandleTypeDef *i2c1,
                    SPI_HandleTypeDef *spi1,
                    SPI_HandleTypeDef *spi2,
                    SPI_HandleTypeDef *spi3,
                    UART_HandleTypeDef *usart1,
                    TIM_HandleTypeDef *tim2)
{
  if (app == NULL)
  {
    return -1;
  }

  memset(app, 0, sizeof(*app));

  int init_result = cansat_devices_init(&app->devices,
                                        i2c1,
                                        spi1,
                                        spi2,
                                        spi3,
                                        usart1,
                                        tim2,
                                        &app->init_status);
  cansat_telemetry_queue_init(&app->telemetry_queue);
  cansat_sd_log_init(&app->sd_log,
                     &app->devices.sdcard,
                     (app->init_status.sdcard == 0) ? 1U : 0U);
  cansat_csv_log_init(&app->csv_log,
                      &app->devices.sdcard,
                      (app->init_status.sdcard == 0) ? 1U : 0U);
  cansat_tx_queue_init(&app->tx_queue);
  if (init_result != 0)
  {
    cansat_log_device_init_failures(&app->init_status,
                                    &app->telemetry_queue,
                                    &app->sd_log);
  }

  if (cansat_actuator_init(&app->actuator,
                           &app->devices.servo1,
                           &app->devices.servo2) != 0)
  {
    init_result = -1;
    (void)cansat_log_init_failure(&app->telemetry_queue,
                                  &app->sd_log,
                                  CANSAT_DEVICE_ACTUATOR,
                                  (uint8_t)-1);
  }

  int calibrate_result = cansat_calibrate_ground(&app->devices,
                                                  &app->ground_reference);
  if (calibrate_result != 0)
  {
    init_result = -1;
    (void)cansat_log_init_failure(&app->telemetry_queue,
                                  &app->sd_log,
                                  CANSAT_DEVICE_GROUND_CAL,
                                  (uint8_t)calibrate_result);
  }

  int state_result = cansat_state_init(&app->state_machine,
                                       &app->ground_reference);
  if (state_result != 0)
  {
    init_result = -1;
    (void)cansat_log_init_failure(&app->telemetry_queue,
                                  &app->sd_log,
                                  CANSAT_DEVICE_STATE_MACHINE,
                                  (uint8_t)state_result);
  }

  int bme_result = bme688_start(&app->devices.bme688);
  if (bme_result != 0)
  {
    init_result = -1;
    (void)cansat_log_init_failure(&app->telemetry_queue,
                                  &app->sd_log,
                                  CANSAT_DEVICE_BME688,
                                  (uint8_t)bme_result);
  }

  int sht_result = sht45_start(&app->devices.sht45);
  if (sht_result != 0)
  {
    init_result = -1;
    (void)cansat_log_init_failure(&app->telemetry_queue,
                                  &app->sd_log,
                                  CANSAT_DEVICE_SHT45,
                                  (uint8_t)sht_result);
  }

  app->init_result = init_result;
  return init_result;
}

int cansat_app_arm(cansat_app_t *app)
{
  if ((app == NULL) || (app->init_result != 0))
  {
    return -1;
  }
  int result = cansat_actuator_arm(&app->actuator);
  if (result != 0)
  {
    report_runtime_failure(app, CANSAT_DEVICE_ACTUATOR, result);
  }
  return result;
}

int cansat_app_disarm(cansat_app_t *app)
{
  if (app == NULL)
  {
    return -1;
  }
  int result = cansat_actuator_disarm(&app->actuator);
  if (result != 0)
  {
    report_runtime_failure(app, CANSAT_DEVICE_ACTUATOR, result);
  }
  return result;
}

void cansat_app_update(cansat_app_t *app)
{
  if (app == NULL)
  {
    return;
  }

  uint32_t now_ms = HAL_GetTick();

  /* Drain gas readings between frame ticks so no heater step is missed. */
  cansat_gas_update(&app->devices.gas, now_ms);

  if ((now_ms - app->last_sample_ms) >= CANSAT_SAMPLE_PERIOD_MS)
  {
    app->last_sample_ms = now_ms;

    cansat_frame_capture(&app->flight_frame, &app->devices, &app->state_machine);
    app->flight_frame.seq = app->frame_seq;
    app->frame_seq++;

    int state_result = cansat_state_update(&app->state_machine,
                                           &app->flight_frame,
                                           &app->ground_reference);
    if (state_result != 0)
    {
      report_runtime_failure(app, CANSAT_DEVICE_STATE_MACHINE, state_result);
    }

    uint32_t actions = cansat_state_actions(
        cansat_state_get(&app->state_machine));
    int actuator_result = cansat_actuator_apply(&app->actuator, actions);
    if (actuator_result != 0)
    {
      report_runtime_failure(app, CANSAT_DEVICE_ACTUATOR, actuator_result);
    }

#if CANSAT_GAS_ALWAYS_ON != 0
    uint8_t gas_wanted = 1U;
#else
    uint8_t gas_wanted =
        (app->state_machine.state != CANSAT_STATE_ASCENT) ? 1U : 0U;
#endif
    int gas_result = cansat_gas_set_active(&app->devices.gas, gas_wanted);
    if (gas_result != 0)
    {
      report_runtime_failure(app, CANSAT_DEVICE_BME688, gas_result);
    }
    uint8_t gas_error = cansat_gas_take_error(&app->devices.gas);
    if (gas_error != 0U)
    {
      report_runtime_failure(app, CANSAT_DEVICE_BME688, (int)gas_error);
    }

    if ((app->state_machine.state == CANSAT_STATE_DESCENT) ||
        (app->state_machine.state == CANSAT_STATE_LANDING))
    {
      int sht_result = sht45_start(&app->devices.sht45);
      if (sht_result != 0)
      {
        report_runtime_failure(app, CANSAT_DEVICE_SHT45, sht_result);
      }
    }

    int log_result = cansat_log_frame_csv(&app->csv_log,
                                          &app->flight_frame);
    if (log_result != 0)
    {
      report_runtime_failure(app, CANSAT_DEVICE_SDCARD, log_result);
    }
  }

  if ((now_ms - app->last_telemetry_ms) >= CANSAT_TELEMETRY_PERIOD_MS)
  {
    app->last_telemetry_ms = now_ms;
    app->tx_seq++;
    int tx_result = cansat_telemetry_enqueue_frame(&app->tx_queue,
                                                   &app->flight_frame,
                                                   app->tx_seq);
    if (tx_result != 0)
    {
      report_runtime_failure(app, CANSAT_DEVICE_TELEMETRY, tx_result);
    }
    int flush_result = cansat_csv_log_flush(&app->csv_log);
    if (flush_result != 0)
    {
      report_runtime_failure(app, CANSAT_DEVICE_SDCARD, flush_result);
    }
  }

  service_radio(app);
}
