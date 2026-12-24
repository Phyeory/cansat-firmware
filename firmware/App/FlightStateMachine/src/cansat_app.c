#include "cansat_app.h"
#include "cansat_state.h"

#include "cansat_init_failure.h"
#include "stm32g4xx_hal.h"

#include <stddef.h>
#include <string.h>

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

  (void)cansat_state_init(&app->state_machine, &app->ground_reference);
  (void)cansat_calibrate_ground(&app->devices, &app->ground_reference);
  (void)bme688_start(&app->devices.bme688);
  (void)sht45_start(&app->devices.sht45);

  return init_result;
}

/** Need to change this entire logic to base on statemachine. */
void cansat_app_update(cansat_app_t *app)
{
  if (app == NULL)
  {
    return;
  }

  uint32_t now_ms = HAL_GetTick();

  if ((now_ms - app->last_sample_ms) >= CANSAT_SAMPLE_PERIOD_MS)
  {
    app->last_sample_ms = now_ms; /* set the last sample time to now (when the sample is taken)*/

    /* Capture the latest frame from the devices. */
    cansat_frame_capture(&app->flight_frame, &app->devices, &app->state_machine);
    app->flight_frame.seq = app->frame_seq;
    app->frame_seq++;


    (void)cansat_state_update(&app->state_machine,
                  &app->flight_frame,
                  &app->ground_reference); /*updates with the latest frame */

    (void)cansat_log_frame_csv(&app->csv_log, &app->flight_frame); /** Log the frame to CSV (Storing)*/

    if (app->state_machine.state == CANSAT_STATE_DESCENT || app->state_machine.state == CANSAT_STATE_LANDING)
    {
    (void)bme688_start(&app->devices.bme688);
    (void)sht45_start(&app->devices.sht45);
    }
    if (app->state_machine.state == CANSAT_STATE_LANDING)
    {
      (void)servo_set_angle(&app->devices.servo2,
                SERVO_M0090_MAX_ANGLE_DEG); /* Move fins to maximum angle. */
      (void)servo_enable(&app->devices.servo2);
    }
    if (app->state_machine.state == CANSAT_STATE_DESCENT)
    {
      (void)servo_set_angle(&app->devices.servo1,
                SERVO_SG90_MAX_ANGLE_DEG); 

      (void)servo_enable(&app->devices.servo1);
      /* Move parachute servo to maximum angle. */
    }

  }

  if ((now_ms - app->last_telemetry_ms) >= CANSAT_TELEMETRY_PERIOD_MS)
  {
    app->last_telemetry_ms = now_ms;
    app->tx_seq++;
    (void)cansat_telemetry_enqueue_frame(&app->tx_queue,
                                         &app->flight_frame,
                                         app->tx_seq);
  }

  cansat_tx_packet_t tx_packet;
  while (cansat_tx_queue_pop(&app->tx_queue, &tx_packet) == 0)
  {
    if (app->init_status.radio == 0)
    {
      (void)radio_send(&app->devices.radio,
                       tx_packet.data,
                       tx_packet.len);
    }
  }
}
