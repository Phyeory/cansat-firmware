#include "cansat_telemetry.h"

#include "stm32g4xx_hal.h"

#include <stddef.h>
#include <string.h>

void cansat_telemetry_queue_init(cansat_telemetry_queue_t *queue)
{
  if (queue == NULL)
  {
    return;
  }

  memset(queue, 0, sizeof(*queue));
}

int cansat_telemetry_queue_push(cansat_telemetry_queue_t *queue,
                                const cansat_telemetry_event_t *event)
{
  if ((queue == NULL) || (event == NULL) ||
      (queue->count >= CANSAT_TELEMETRY_QUEUE_SIZE))
  {
    return -1;
  }

  queue->events[queue->head] = *event;
  queue->head = (uint16_t)((queue->head + 1U) % CANSAT_TELEMETRY_QUEUE_SIZE);
  queue->count++;
  return 0;
}

int cansat_telemetry_queue_pop(cansat_telemetry_queue_t *queue,
                               cansat_telemetry_event_t *event)
{
  if ((queue == NULL) || (event == NULL) || (queue->count == 0U))
  {
    return -1;
  }

  *event = queue->events[queue->tail];
  queue->tail = (uint16_t)((queue->tail + 1U) % CANSAT_TELEMETRY_QUEUE_SIZE);
  queue->count--;
  return 0;
}

uint16_t cansat_telemetry_queue_count(const cansat_telemetry_queue_t *queue)
{
  return (queue == NULL) ? 0U : queue->count;
}

void cansat_sd_log_init(cansat_sd_log_t *log, sdcard_t *sd, uint8_t sd_ready)
{
  if (log == NULL)
  {
    return;
  }

  memset(log, 0, sizeof(*log));
  log->sd = sd;
  log->sd_ready = sd_ready;
  log->next_lba = CANSAT_SD_LOG_START_LBA;
}

int cansat_sd_log_append(cansat_sd_log_t *log,
                         const cansat_telemetry_event_t *event)
{
  if ((log == NULL) || (event == NULL))
  {
    return -1;
  }
  if (log->sd_ready == 0U)
  {
    return -2;
  }

  if ((log->used + sizeof(*event)) > CANSAT_TELEMETRY_BLOCK_SIZE)
  {
    if (cansat_sd_log_flush(log) != 0)
    {
      return -3;
    }
  }

  memcpy(&log->block[log->used], event, sizeof(*event));
  log->used = (uint16_t)(log->used + sizeof(*event));
  return 0;
}

int cansat_sd_log_flush(cansat_sd_log_t *log)
{
  if ((log == NULL) || (log->sd == NULL) || (log->sd_ready == 0U))
  {
    return -1;
  }
  if (log->used == 0U)
  {
    return 0;
  }

  if (log->used < CANSAT_TELEMETRY_BLOCK_SIZE)
  {
    memset(&log->block[log->used], 0,
           (size_t)(CANSAT_TELEMETRY_BLOCK_SIZE - log->used));
  }

  int result = sdcard_write_block(log->sd, log->next_lba, log->block);
  if (result != 0)
  {
    return -2;
  }

  log->next_lba++;
  log->used = 0U;
  memset(log->block, 0, sizeof(log->block));
  return 0;
}

int cansat_log_init_failure(cansat_telemetry_queue_t *queue,
                            cansat_sd_log_t *log,
                            cansat_device_id_t device,
                            uint8_t status)
{
  cansat_telemetry_event_t event;
  memset(&event, 0, sizeof(event));
  event.timestamp_ms = HAL_GetTick();
  event.type = CANSAT_TELEMETRY_INIT_FAILURE;
  event.device = (uint8_t)device;
  event.status = status;

  int queue_result = cansat_telemetry_queue_push(queue, &event);
  int sd_result = cansat_sd_log_append(log, &event);
  if (sd_result == 0)
  {
    sd_result = cansat_sd_log_flush(log);
  }

  return (queue_result == 0) ? sd_result : queue_result;
}
