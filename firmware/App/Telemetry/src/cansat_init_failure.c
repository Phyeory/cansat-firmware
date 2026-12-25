#include "cansat_init_failure.h"

#include "stm32g4xx_hal.h"

#include <stddef.h>
#include <string.h>

static int log_event(cansat_telemetry_queue_t *queue,
                     cansat_sd_log_t *log,
                     uint8_t type,
                     cansat_device_id_t device,
                     uint8_t status)
{
  cansat_telemetry_event_t event;
  memset(&event, 0, sizeof(event));
  event.timestamp_ms = HAL_GetTick();
  event.type = type;
  event.device = (uint8_t)device;
  event.status = status;

  int queue_result = (queue != NULL) ?
      cansat_telemetry_queue_push(queue, &event) : -1;
  int sd_result = (log != NULL) ?
      cansat_sd_log_append(log, &event) : -1;
  if (sd_result == 0)
  {
    sd_result = cansat_sd_log_flush(log);
  }

  return (queue_result == 0) ? sd_result : queue_result;
}

int cansat_log_init_failure(cansat_telemetry_queue_t *queue,
                            cansat_sd_log_t *log,
                            cansat_device_id_t device,
                            uint8_t status)
{
  return log_event(queue, log, CANSAT_TELEMETRY_INIT_FAILURE, device, status);
}

int cansat_log_runtime_failure(cansat_telemetry_queue_t *queue,
                               cansat_sd_log_t *log,
                               cansat_device_id_t device,
                               uint8_t status)
{
  return log_event(queue, log, CANSAT_TELEMETRY_RUNTIME_FAILURE,
                   device, status);
}

int cansat_log_sd_event(cansat_sd_log_t *log,
                        uint8_t type,
                        cansat_device_id_t device,
                        uint8_t status)
{
  if (log == NULL)
  {
    return -1;
  }

  cansat_telemetry_event_t event;
  memset(&event, 0, sizeof(event));
  event.timestamp_ms = HAL_GetTick();
  event.type = type;
  event.device = (uint8_t)device;
  event.status = status;

  if (cansat_sd_log_append(log, &event) != 0)
  {
    return -1;
  }
  return cansat_sd_log_flush(log);
}

void cansat_log_device_init_failures(const cansat_devices_status_t *status,
                                     cansat_telemetry_queue_t *queue,
                                     cansat_sd_log_t *log)
{
  if ((status == NULL) || (queue == NULL) || (log == NULL))
  {
    return;
  }

  if (status->bme688 != 0)
  {
    (void)cansat_log_init_failure(queue, log,
                                  CANSAT_DEVICE_BME688,
                                  (uint8_t)status->bme688);
  }
  if (status->bmp581 != 0)
  {
    (void)cansat_log_init_failure(queue, log,
                                  CANSAT_DEVICE_BMP581,
                                  (uint8_t)status->bmp581);
  }
  if (status->lsm6dsv != 0)
  {
    (void)cansat_log_init_failure(queue, log,
                                  CANSAT_DEVICE_LSM6DSV,
                                  (uint8_t)status->lsm6dsv);
  }
  if (status->mlx90395 != 0)
  {
    (void)cansat_log_init_failure(queue, log,
                                  CANSAT_DEVICE_MLX90395,
                                  (uint8_t)status->mlx90395);
  }
  if (status->sht45 != 0)
  {
    (void)cansat_log_init_failure(queue, log,
                                  CANSAT_DEVICE_SHT45,
                                  (uint8_t)status->sht45);
  }
  if (status->gnss != 0)
  {
    (void)cansat_log_init_failure(queue, log,
                                  CANSAT_DEVICE_GNSS,
                                  (uint8_t)status->gnss);
  }
  if (status->sdcard != 0)
  {
    (void)cansat_log_init_failure(queue, log,
                                  CANSAT_DEVICE_SDCARD,
                                  (uint8_t)status->sdcard);
  }
  if (status->radio != 0)
  {
    (void)cansat_log_init_failure(queue, log,
                                  CANSAT_DEVICE_RADIO,
                                  (uint8_t)status->radio);
  }
  if (status->servo1 != 0)
  {
    (void)cansat_log_init_failure(queue, log,
                                  CANSAT_DEVICE_SERVO1,
                                  (uint8_t)status->servo1);
  }
  if (status->servo2 != 0)
  {
    (void)cansat_log_init_failure(queue, log,
                                  CANSAT_DEVICE_SERVO2,
                                  (uint8_t)status->servo2);
  }
}
