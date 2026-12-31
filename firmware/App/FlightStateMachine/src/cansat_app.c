#include "cansat_app.h"
#include "cansat_state.h"

#include "cansat_hardware_checks.h"
#include "cansat_init_failure.h"
#include "cansat_protocol.h"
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

static int transmit_packet(cansat_app_t *app,
                           const uint8_t *data,
                           uint16_t len)
{
  if (cansat_link_send(&app->link, data, len) != 0)
  {
    (void)cansat_log_sd_event(&app->sd_log,
                              CANSAT_TELEMETRY_RUNTIME_FAILURE,
                              CANSAT_DEVICE_RADIO,
                              (uint8_t)-1);
    return -1;
  }
  return 0;
}

static uint8_t app_status_flags(const cansat_app_t *app)
{
  uint8_t flags = 0U;

  if (app == NULL)
  {
    return 0U;
  }
  if (app->actuator.armed != 0U)
  {
    flags |= (uint8_t)CANSAT_PROTOCOL_FLAG_ARMED;
  }
  if (app->actuator.parachute_deployed != 0U)
  {
    flags |= (uint8_t)CANSAT_PROTOCOL_FLAG_PARACHUTE_DEPLOYED;
  }
  if (app->actuator.fins_deployed != 0U)
  {
    flags |= (uint8_t)CANSAT_PROTOCOL_FLAG_FINS_DEPLOYED;
  }
  if (((app->flight_frame.valid_mask & CANSAT_FRAME_BME688_VALID) != 0U) &&
      (app->flight_frame.bme688.gas_valid != 0U))
  {
    flags |= (uint8_t)CANSAT_PROTOCOL_FLAG_GAS_VALID;
  }
  return flags;
}

static int send_ack(cansat_app_t *app,
                    uint32_t seq,
                    uint8_t command_id,
                    uint8_t result,
                    const radio_settings_t *reported)
{
  radio_t radio = app->devices.radio;
  uint8_t packet[CANSAT_PROTOCOL_ACK_PACKET_LEN];
  uint16_t len = 0U;

  if (reported != NULL)
  {
    radio.frequency_hz = reported->frequency_hz;
    radio.power_dbm = reported->power_dbm;
    radio.bandwidth_khz = reported->bandwidth_khz;
    radio.spreading_factor = reported->spreading_factor;
    radio.coding_rate_num = reported->coding_rate_num;
    radio.coding_rate_den = reported->coding_rate_den;
    radio.sync_word = reported->sync_word;
    radio.crc_on = reported->crc_on;
  }

  if (cansat_protocol_encode_ack(seq,
                                 command_id,
                                 result,
                                 (uint8_t)app->state_machine.state,
                                 app_status_flags(app),
                                 &radio,
                                 HAL_GetTick(),
                                 packet,
                                 (uint16_t)sizeof(packet),
                                 &len) != 0)
  {
    return 0;
  }
  (void)transmit_packet(app, packet, len);
  return 1;
}

static void apply_radio_settings(cansat_app_t *app,
                                 const radio_settings_t *settings)
{
  if (radio_set_settings(&app->devices.radio, settings) != 0)
  {
    report_runtime_failure(app, CANSAT_DEVICE_RADIO, -1);
    return;
  }
  if (radio_start_receive(&app->devices.radio) != 0)
  {
    report_runtime_failure(app, CANSAT_DEVICE_RADIO, -1);
  }
}

static uint16_t debug_ok_mask(const cansat_hardware_check_t *checks)
{
  uint16_t mask = 0U;

  if (checks == NULL)
  {
    return 0U;
  }
  if (checks->bme688_ok != 0U)
  {
    mask |= (uint16_t)(1U << (CANSAT_DEVICE_BME688 - 1U));
  }
  if (checks->bmp581_ok != 0U)
  {
    mask |= (uint16_t)(1U << (CANSAT_DEVICE_BMP581 - 1U));
  }
  if (checks->lsm6dsv_ok != 0U)
  {
    mask |= (uint16_t)(1U << (CANSAT_DEVICE_LSM6DSV - 1U));
  }
  if (checks->mlx90395_ok != 0U)
  {
    mask |= (uint16_t)(1U << (CANSAT_DEVICE_MLX90395 - 1U));
  }
  if (checks->sht45_ok != 0U)
  {
    mask |= (uint16_t)(1U << (CANSAT_DEVICE_SHT45 - 1U));
  }
  if (checks->gnss_ok != 0U)
  {
    mask |= (uint16_t)(1U << (CANSAT_DEVICE_GNSS - 1U));
  }
  if (checks->sd_readback_ok != 0U)
  {
    mask |= (uint16_t)(1U << (CANSAT_DEVICE_SDCARD - 1U));
  }
  if (checks->radio_ok != 0U)
  {
    mask |= (uint16_t)(1U << (CANSAT_DEVICE_RADIO - 1U));
  }
  if (checks->servo1_ok != 0U)
  {
    mask |= (uint16_t)(1U << (CANSAT_DEVICE_SERVO1 - 1U));
  }
  if (checks->servo2_ok != 0U)
  {
    mask |= (uint16_t)(1U << (CANSAT_DEVICE_SERVO2 - 1U));
  }
  return mask;
}

static void send_debug_result(cansat_app_t *app, uint32_t seq)
{
  cansat_hardware_check_t checks;
  memset(&checks, 0, sizeof(checks));
  (void)cansat_hardware_checks_run(&app->devices, &checks);

  uint8_t packet[CANSAT_PROTOCOL_DEBUG_PACKET_LEN];
  uint16_t len = 0U;
  if (cansat_protocol_encode_debug(seq,
                                   HAL_GetTick(),
                                   debug_ok_mask(&checks),
                                   packet,
                                   (uint16_t)sizeof(packet),
                                   &len) == 0)
  {
    (void)transmit_packet(app, packet, len);
  }
}

static int handle_command(cansat_app_t *app,
                          const cansat_protocol_command_t *command)
{
  uint8_t result = CANSAT_PROTOCOL_RESULT_INVALID;
  radio_settings_t requested;
  memset(&requested, 0, sizeof(requested));
  const radio_settings_t *reported = NULL;
  uint8_t apply_after_ack = 0U;
  uint8_t run_debug = 0U;

  switch (command->id)
  {
  case CANSAT_PROTOCOL_CMD_PING:
    result = CANSAT_PROTOCOL_RESULT_OK;
    break;

  case CANSAT_PROTOCOL_CMD_DEBUG:
    result = CANSAT_PROTOCOL_RESULT_OK;
    run_debug = 1U;
    break;

  case CANSAT_PROTOCOL_CMD_SET_ARMED:
    if (command->armed != 0U)
    {
      result = (cansat_app_arm(app) == 0) ? CANSAT_PROTOCOL_RESULT_OK
                                          : CANSAT_PROTOCOL_RESULT_FAILED;
    }
    else
    {
      result = (cansat_app_disarm(app) == 0) ? CANSAT_PROTOCOL_RESULT_OK
                                             : CANSAT_PROTOCOL_RESULT_FAILED;
    }
    break;

  case CANSAT_PROTOCOL_CMD_DEPLOY_PARACHUTE:
  case CANSAT_PROTOCOL_CMD_DEPLOY_FINS:
    if (cansat_actuator_is_armed(&app->actuator) == 0U)
    {
      result = CANSAT_PROTOCOL_RESULT_UNARMED;
    }
    else
    {
      uint32_t action =
          (command->id == CANSAT_PROTOCOL_CMD_DEPLOY_PARACHUTE)
              ? (uint32_t)CANSAT_ACTION_DEPLOY_PARACHUTE
              : (uint32_t)CANSAT_ACTION_DEPLOY_FINS;
      int actuator_result = cansat_actuator_apply(&app->actuator, action);
      if (actuator_result != 0)
      {
        report_runtime_failure(app, CANSAT_DEVICE_ACTUATOR, actuator_result);
        result = CANSAT_PROTOCOL_RESULT_FAILED;
      }
      else
      {
        result = CANSAT_PROTOCOL_RESULT_OK;
      }
    }
    break;

  case CANSAT_PROTOCOL_CMD_SET_RADIO:
    requested.frequency_hz = command->frequency_hz;
    requested.power_dbm = command->power_dbm;
    requested.bandwidth_khz = command->bandwidth_khz;
    requested.spreading_factor = command->spreading_factor;
    requested.coding_rate_num = command->coding_rate_num;
    requested.coding_rate_den = command->coding_rate_den;
    requested.sync_word = command->sync_word;
    requested.crc_on = command->crc_on;
    if (radio_settings_supported(&requested) != 0)
    {
      result = CANSAT_PROTOCOL_RESULT_INVALID;
    }
    else if (radio_settings_uk_legal(&requested) == 0)
    {
      result = CANSAT_PROTOCOL_RESULT_REJECTED;
    }
    else
    {
      result = CANSAT_PROTOCOL_RESULT_OK;
      reported = &requested;
      apply_after_ack = 1U;
    }
    break;

  default:
    result = CANSAT_PROTOCOL_RESULT_INVALID;
    break;
  }

  int ack_attempted = send_ack(app,
                               command->seq,
                               command->id,
                               result,
                               reported);
  if (apply_after_ack != 0U)
  {
    apply_radio_settings(app, &requested);
  }
  if (run_debug != 0U)
  {
    send_debug_result(app, command->seq);
  }
  return ack_attempted;
}

static void service_link(cansat_app_t *app)
{
  if ((app == NULL) || (app->link.count == 0U))
  {
    return;
  }

  uint8_t link_used = 0U;
  uint8_t rx_buffer[CANSAT_PROTOCOL_MAX_PACKET];
  uint16_t rx_len = 0U;
  while (cansat_link_receive(&app->link,
                             rx_buffer,
                             (uint16_t)sizeof(rx_buffer),
                             &rx_len) == 1)
  {
    cansat_protocol_command_t command;
    if (cansat_protocol_decode_command(rx_buffer, rx_len, &command) == 0)
    {
      link_used = (uint8_t)handle_command(app, &command);
    }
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
    (void)transmit_packet(app, payload, len);
    link_used = 1U;
  }

  cansat_tx_packet_t packet;
  while (cansat_tx_queue_pop(&app->tx_queue, &packet) == 0)
  {
    (void)transmit_packet(app, packet.data, packet.len);
    link_used = 1U;
  }

  if (link_used != 0U)
  {
    if (cansat_link_start_receive(&app->link) != 0)
    {
      report_runtime_failure(app, CANSAT_DEVICE_RADIO, -1);
    }
  }
}

int cansat_app_init(cansat_app_t *app,
                    I2C_HandleTypeDef *i2c1,
                    SPI_HandleTypeDef *spi1,
                    SPI_HandleTypeDef *spi2,
                    SPI_HandleTypeDef *spi3,
                    UART_HandleTypeDef *usart1,
                    PCD_HandleTypeDef *usb_fs,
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
  cansat_link_init(&app->link);
  if (app->init_status.radio == 0)
  {
    if (radio_start_receive(&app->devices.radio) != 0)
    {
      app->init_status.radio = -1;
      init_result = -1;
    }
  }
  if (app->init_status.radio == 0)
  {
    (void)cansat_link_add_radio(&app->link, &app->devices.radio);
  }
  if (usb_serial_init(&app->devices.usb, usb_fs) == 0)
  {
    (void)cansat_link_add_usb(&app->link, &app->devices.usb);
  }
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
  cansat_link_service(&app->link);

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
    uint8_t packet[CANSAT_TX_PACKET_SIZE];
    uint16_t packet_len = 0U;
    int encode_result = cansat_protocol_encode_telemetry(
        &app->flight_frame,
        (uint8_t)app->state_machine.state,
        app_status_flags(app),
        app->tx_seq,
        packet,
        (uint16_t)sizeof(packet),
        &packet_len);
    if (encode_result != 0)
    {
      report_runtime_failure(app, CANSAT_DEVICE_TELEMETRY, encode_result);
    }
    else
    {
      int tx_result = cansat_tx_queue_push(&app->tx_queue,
                                           packet,
                                           packet_len);
      if (tx_result != 0)
      {
        report_runtime_failure(app, CANSAT_DEVICE_TELEMETRY, tx_result);
      }
    }
    int flush_result = cansat_csv_log_flush(&app->csv_log);
    if (flush_result != 0)
    {
      report_runtime_failure(app, CANSAT_DEVICE_SDCARD, flush_result);
    }
  }

  service_link(app);
}
