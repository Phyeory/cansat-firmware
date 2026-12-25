#pragma once

#include "cansat_config.h"
#include "cansat_event_queue.h"
#include "cansat_frame.h"

#include <stdint.h>

typedef struct
{
  uint8_t data[CANSAT_TX_PACKET_SIZE];
  uint16_t len;
} cansat_tx_packet_t;

typedef struct
{
  cansat_tx_packet_t packets[CANSAT_TX_QUEUE_SIZE];
  uint16_t head;
  uint16_t tail;
  uint16_t count;
} cansat_tx_queue_t;

void cansat_tx_queue_init(cansat_tx_queue_t *queue);
int cansat_tx_queue_push(cansat_tx_queue_t *queue,
                         const uint8_t *data,
                         uint16_t len);
int cansat_tx_queue_pop(cansat_tx_queue_t *queue,
                        cansat_tx_packet_t *packet);
uint16_t cansat_tx_queue_count(const cansat_tx_queue_t *queue);
int cansat_telemetry_enqueue_frame(cansat_tx_queue_t *queue,
                                   const cansat_frame_t *frame,
                                   uint32_t seq);
int cansat_telemetry_enqueue_event(cansat_tx_queue_t *queue,
                                   const cansat_telemetry_event_t *event);
