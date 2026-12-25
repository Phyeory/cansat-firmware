#include "test_support.h"
#include "tests.h"

#include "cansat_event_log.h"
#include "cansat_event_queue.h"
#include "cansat_init_failure.h"
#include "cansat_telemetry_format.h"
#include "cansat_tx_queue.h"

#include <string.h>

int test_tx_queue(void)
{
  cansat_tx_queue_t queue;
  cansat_tx_packet_t packet;
  uint8_t data[8];

  cansat_tx_queue_init(NULL);
  TEST_ASSERT(cansat_tx_queue_count(NULL) == 0U);
  cansat_tx_queue_init(&queue);
  TEST_ASSERT(cansat_tx_queue_pop(&queue, &packet) == -1);
  TEST_ASSERT(cansat_tx_queue_pop(NULL, &packet) == -1);
  TEST_ASSERT(cansat_tx_queue_pop(&queue, NULL) == -1);
  TEST_ASSERT(cansat_tx_queue_push(NULL, data, 1U) == -1);
  TEST_ASSERT(cansat_tx_queue_push(&queue, NULL, 1U) == -1);
  TEST_ASSERT(cansat_tx_queue_push(&queue, data, 0U) == -1);
  TEST_ASSERT(cansat_tx_queue_push(&queue, data, 256U) == -1);

  for (uint16_t i = 0U; i < CANSAT_TX_QUEUE_SIZE; i++)
  {
    data[0] = (uint8_t)i;
    data[1] = (uint8_t)(i + 10U);
    TEST_ASSERT(cansat_tx_queue_push(&queue, data, 2U) == 0);
    TEST_ASSERT(cansat_tx_queue_count(&queue) == (uint16_t)(i + 1U));
  }
  TEST_ASSERT(cansat_tx_queue_push(&queue, data, 2U) == -1);
  TEST_ASSERT(cansat_tx_queue_count(&queue) == CANSAT_TX_QUEUE_SIZE);

  for (uint16_t i = 0U; i < CANSAT_TX_QUEUE_SIZE; i++)
  {
    TEST_ASSERT(cansat_tx_queue_pop(&queue, &packet) == 0);
    TEST_ASSERT(packet.len == 2U);
    TEST_ASSERT(packet.data[0] == (uint8_t)i);
    TEST_ASSERT(packet.data[1] == (uint8_t)(i + 10U));
  }
  TEST_ASSERT(cansat_tx_queue_count(&queue) == 0U);

  for (uint16_t i = 0U; i < 2U; i++)
  {
    data[0] = (uint8_t)(100U + i);
    TEST_ASSERT(cansat_tx_queue_push(&queue, data, 1U) == 0);
  }
  for (uint16_t i = 0U; i < 2U; i++)
  {
    TEST_ASSERT(cansat_tx_queue_pop(&queue, &packet) == 0);
    TEST_ASSERT(packet.data[0] == (uint8_t)(100U + i));
  }
  for (uint16_t i = 0U; i < CANSAT_TX_QUEUE_SIZE; i++)
  {
    data[0] = (uint8_t)(200U + i);
    TEST_ASSERT(cansat_tx_queue_push(&queue, data, 1U) == 0);
  }
  for (uint16_t i = 0U; i < CANSAT_TX_QUEUE_SIZE; i++)
  {
    TEST_ASSERT(cansat_tx_queue_pop(&queue, &packet) == 0);
    TEST_ASSERT(packet.data[0] == (uint8_t)(200U + i));
  }

  cansat_frame_t frame;
  memset(&frame, 0, sizeof(frame));
  frame.valid_mask = CANSAT_FRAME_BMP581_VALID;
  frame.bmp581.temp_c = 20.25f;
  frame.bmp581.pressure_hpa = 1013.5f;
  cansat_tx_queue_init(&queue);
  TEST_ASSERT(cansat_telemetry_enqueue_frame(&queue, &frame, 42U) == 0);
  TEST_ASSERT(cansat_tx_queue_count(&queue) == 1U);
  TEST_ASSERT(cansat_tx_queue_pop(&queue, &packet) == 0);

  char expected[CANSAT_TX_PACKET_SIZE + 1U];
  uint16_t expected_len = 0U;
  TEST_ASSERT(cansat_frame_to_json(&frame, 42U, expected,
                                   (uint16_t)sizeof(expected),
                                   &expected_len) == 0);
  TEST_ASSERT(packet.len == expected_len);
  TEST_ASSERT(memcmp(packet.data, expected, expected_len) == 0);

  TEST_ASSERT(cansat_telemetry_enqueue_frame(&queue, NULL, 1U) == -1);
  TEST_ASSERT(cansat_telemetry_enqueue_frame(NULL, &frame, 1U) == -1);
  for (uint16_t i = 0U; i < CANSAT_TX_QUEUE_SIZE; i++)
  {
    TEST_ASSERT(cansat_telemetry_enqueue_frame(&queue, &frame, i) == 0);
  }
  TEST_ASSERT(cansat_telemetry_enqueue_frame(&queue, &frame, 99U) == -1);
  return 0;
}

int test_event_queue(void)
{
  cansat_telemetry_queue_t queue;
  cansat_telemetry_event_t event;
  cansat_telemetry_event_t popped;

  cansat_telemetry_queue_init(NULL);
  TEST_ASSERT(cansat_telemetry_queue_count(NULL) == 0U);
  cansat_telemetry_queue_init(&queue);
  TEST_ASSERT(cansat_telemetry_queue_pop(&queue, &popped) == -1);
  TEST_ASSERT(cansat_telemetry_queue_pop(NULL, &popped) == -1);
  TEST_ASSERT(cansat_telemetry_queue_pop(&queue, NULL) == -1);
  TEST_ASSERT(cansat_telemetry_queue_push(NULL, &event) == -1);
  TEST_ASSERT(cansat_telemetry_queue_push(&queue, NULL) == -1);

  for (uint16_t i = 0U; i < CANSAT_EVENT_QUEUE_SIZE; i++)
  {
    memset(&event, 0, sizeof(event));
    event.timestamp_ms = 1000U + i;
    event.type = CANSAT_TELEMETRY_INIT_FAILURE;
    event.device = (uint8_t)(i + 1U);
    event.status = (uint8_t)(i + 5U);
    event.detail = 0x12340000U + i;
    TEST_ASSERT(cansat_telemetry_queue_push(&queue, &event) == 0);
  }
  TEST_ASSERT(cansat_telemetry_queue_count(&queue) == CANSAT_EVENT_QUEUE_SIZE);
  TEST_ASSERT(cansat_telemetry_queue_push(&queue, &event) == -1);

  for (uint16_t i = 0U; i < CANSAT_EVENT_QUEUE_SIZE; i++)
  {
    TEST_ASSERT(cansat_telemetry_queue_pop(&queue, &popped) == 0);
    TEST_ASSERT(popped.timestamp_ms == 1000U + i);
    TEST_ASSERT(popped.device == (uint8_t)(i + 1U));
    TEST_ASSERT(popped.status == (uint8_t)(i + 5U));
    TEST_ASSERT(popped.detail == 0x12340000U + i);
  }
  TEST_ASSERT(cansat_telemetry_queue_count(&queue) == 0U);

  for (uint16_t i = 0U; i < 3U; i++)
  {
    memset(&event, 0, sizeof(event));
    event.device = (uint8_t)(10U + i);
    TEST_ASSERT(cansat_telemetry_queue_push(&queue, &event) == 0);
    TEST_ASSERT(cansat_telemetry_queue_pop(&queue, &popped) == 0);
    TEST_ASSERT(popped.device == (uint8_t)(10U + i));
  }
  for (uint16_t i = 0U; i < CANSAT_EVENT_QUEUE_SIZE; i++)
  {
    memset(&event, 0, sizeof(event));
    event.device = (uint8_t)(20U + i);
    TEST_ASSERT(cansat_telemetry_queue_push(&queue, &event) == 0);
  }
  for (uint16_t i = 0U; i < CANSAT_EVENT_QUEUE_SIZE; i++)
  {
    TEST_ASSERT(cansat_telemetry_queue_pop(&queue, &popped) == 0);
    TEST_ASSERT(popped.device == (uint8_t)(20U + i));
  }
  return 0;
}

int test_init_failure_logging(void)
{
  cansat_telemetry_queue_t queue;
  cansat_sd_log_t log;
  cansat_devices_status_t status;
  sdcard_t sd;
  cansat_telemetry_event_t event;
  cansat_telemetry_event_t stored;

  memset(&sd, 0, sizeof(sd));
  fake_hal.tick = 1234U;
  cansat_telemetry_queue_init(&queue);
  cansat_sd_log_init(&log, &sd, 1U);
  status.bme688 = 1;
  status.bmp581 = 2;
  status.lsm6dsv = 3;
  status.mlx90395 = 4;
  status.sht45 = 5;
  status.gnss = 6;
  status.sdcard = 7;
  status.radio = 8;
  status.servo1 = 9;
  status.servo2 = 10;

  cansat_log_device_init_failures(&status, &queue, &log);
  TEST_ASSERT(cansat_telemetry_queue_count(&queue) == 10U);
  TEST_ASSERT(fake_sd_write_count == 10U);
  TEST_ASSERT(log.next_lba == CANSAT_SD_EVENT_LOG_START_LBA + 10U);

  memcpy(&stored, fake_sd_memory[CANSAT_SD_EVENT_LOG_START_LBA],
         sizeof(stored));
  TEST_ASSERT(stored.timestamp_ms == 1234U);
  TEST_ASSERT(stored.type == CANSAT_TELEMETRY_INIT_FAILURE);
  TEST_ASSERT(stored.device == CANSAT_DEVICE_BME688);
  TEST_ASSERT(stored.status == 1U);

  for (uint8_t i = 0U; i < 10U; i++)
  {
    TEST_ASSERT(cansat_telemetry_queue_pop(&queue, &event) == 0);
    TEST_ASSERT(event.type == CANSAT_TELEMETRY_INIT_FAILURE);
    TEST_ASSERT(event.device == (uint8_t)(i + 1U));
    TEST_ASSERT(event.status == (uint8_t)(i + 1U));
    TEST_ASSERT(event.timestamp_ms == 1234U);
  }

  cansat_log_device_init_failures(NULL, &queue, &log);
  cansat_log_device_init_failures(&status, NULL, &log);
  cansat_log_device_init_failures(&status, &queue, NULL);
  TEST_ASSERT(cansat_telemetry_queue_count(&queue) == 0U);

  fake_devices_reset();
  fake_hal.tick = 4321U;
  cansat_sd_log_init(&log, &sd, 1U);
  memset(&status, 0, sizeof(status));
  status.bmp581 = 7;
  status.radio = 9;
  cansat_log_device_init_failures(&status, &queue, &log);
  TEST_ASSERT(cansat_telemetry_queue_count(&queue) == 2U);
  TEST_ASSERT(fake_sd_write_count == 2U);
  TEST_ASSERT(cansat_telemetry_queue_pop(&queue, &event) == 0);
  TEST_ASSERT(event.device == CANSAT_DEVICE_BMP581);
  TEST_ASSERT(event.status == 7U);
  TEST_ASSERT(cansat_telemetry_queue_pop(&queue, &event) == 0);
  TEST_ASSERT(event.device == CANSAT_DEVICE_RADIO);
  TEST_ASSERT(event.status == 9U);

  cansat_sd_log_init(&log, &sd, 0U);
  TEST_ASSERT(cansat_log_init_failure(&queue, &log,
                                      CANSAT_DEVICE_GNSS, 3U) == -1);
  TEST_ASSERT(cansat_telemetry_queue_count(&queue) == 1U);
  cansat_sd_log_init(&log, &sd, 1U);
  TEST_ASSERT(cansat_log_init_failure(NULL, &log,
                                      CANSAT_DEVICE_GNSS, 4U) == -1);
  TEST_ASSERT(cansat_log_init_failure(&queue, NULL,
                                      CANSAT_DEVICE_GNSS, 5U) == -1);
  return 0;
}
