#include "cansat_tx_queue.h"

#include "cansat_telemetry_format.h"

#include <stddef.h>
#include <string.h>

void cansat_tx_queue_init(cansat_tx_queue_t *queue)
{
  if (queue == NULL)
  {
    return;
  }

  memset(queue, 0, sizeof(*queue));
}

int cansat_tx_queue_push(cansat_tx_queue_t *queue,
                         const uint8_t *data,
                         uint16_t len)
{
  if ((queue == NULL) || (data == NULL) || (len == 0U) ||
      (len > CANSAT_TX_PACKET_SIZE) ||
      (queue->count >= CANSAT_TX_QUEUE_SIZE))
  {
    return -1;
  }

  memcpy(queue->packets[queue->head].data, data, len);
  queue->packets[queue->head].len = len;
  queue->head = (uint16_t)((queue->head + 1U) % CANSAT_TX_QUEUE_SIZE);
  queue->count++;
  return 0;
}

int cansat_tx_queue_pop(cansat_tx_queue_t *queue,
                        cansat_tx_packet_t *packet)
{
  if ((queue == NULL) || (packet == NULL) || (queue->count == 0U))
  {
    return -1;
  }

  *packet = queue->packets[queue->tail];
  queue->tail = (uint16_t)((queue->tail + 1U) % CANSAT_TX_QUEUE_SIZE);
  queue->count--;
  return 0;
}

uint16_t cansat_tx_queue_count(const cansat_tx_queue_t *queue)
{
  return (queue == NULL) ? 0U : queue->count;
}

int cansat_telemetry_enqueue_frame(cansat_tx_queue_t *queue,
                                   const cansat_frame_t *frame,
                                   uint32_t seq)
{
  char json[CANSAT_TX_PACKET_SIZE + 1U];

  int len = cansat_frame_to_json(frame,
                                 seq,
                                 json,
                                 (uint16_t)sizeof(json));
  if ((len <= 0) || (len > (int)CANSAT_TX_PACKET_SIZE))
  {
    return -1;
  }

  return cansat_tx_queue_push(queue, (const uint8_t *)json, (uint16_t)len);
}
