#include "cansat_event_queue.h"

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
      (queue->count >= CANSAT_EVENT_QUEUE_SIZE))
  {
    return -1;
  }

  queue->events[queue->head] = *event;
  queue->head = (uint16_t)((queue->head + 1U) % CANSAT_EVENT_QUEUE_SIZE);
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
  queue->tail = (uint16_t)((queue->tail + 1U) % CANSAT_EVENT_QUEUE_SIZE);
  queue->count--;
  return 0;
}

uint16_t cansat_telemetry_queue_count(const cansat_telemetry_queue_t *queue)
{
  return (queue == NULL) ? 0U : queue->count;
}
