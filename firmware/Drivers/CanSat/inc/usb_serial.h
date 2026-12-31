#pragma once

#include "stm32g4xx_hal.h"

#include <stdint.h>

/* USB CDC-ACM virtual serial port, used as a second transport for the same
 * binary protocol packets the radio carries. */
#define USB_SERIAL_PACKET_SIZE        64U
#define USB_SERIAL_TX_BUFFER_SIZE     1024U
#define USB_SERIAL_RX_QUEUE_SIZE      8U
#define USB_SERIAL_CONTROL_BUFFER_SIZE 128U

typedef struct
{
  PCD_HandleTypeDef *pcd;
  uint8_t initialized;
  uint8_t connected;
  uint8_t configured;
  uint8_t tx_busy;
  uint8_t ep0_state;
  uint8_t line_coding[7];
  uint8_t control_line_state;
  uint8_t ep0_buffer[USB_SERIAL_CONTROL_BUFFER_SIZE];
  uint8_t ep0_rx_buffer[USB_SERIAL_PACKET_SIZE];
  uint16_t ep0_length;
  uint16_t ep0_sent;
  uint8_t tx_buffer[USB_SERIAL_TX_BUFFER_SIZE];
  uint16_t tx_head;
  uint16_t tx_tail;
  uint16_t tx_count;
  uint8_t rx_packet[USB_SERIAL_PACKET_SIZE];
  uint8_t rx_queue[USB_SERIAL_RX_QUEUE_SIZE][USB_SERIAL_PACKET_SIZE];
  uint8_t rx_lengths[USB_SERIAL_RX_QUEUE_SIZE];
  uint8_t rx_head;
  uint8_t rx_tail;
  uint8_t rx_count;
} usb_serial_t;

/* Configure the PCD endpoints and connect the device. Returns 0 on success,
 * -1 on invalid arguments. */
int usb_serial_init(usb_serial_t *usb, PCD_HandleTypeDef *pcd);

/* Pump queued TX chunks. Call from the main loop (interrupt callbacks only
 * flag completion). */
void usb_serial_service(usb_serial_t *usb);

/* 1 when the host has enumerated and configured the CDC device. */
int usb_serial_ready(const usb_serial_t *usb);

/* Queue one protocol packet for transmission. Returns 0 when queued, -1 when
 * the link is not ready or the buffer is full. */
int usb_serial_send(usb_serial_t *usb, const uint8_t *data, uint16_t len);

/* Receive one host packet: 1 packet, 0 nothing pending, -1 error. */
int usb_serial_receive(usb_serial_t *usb,
                       uint8_t *data,
                       uint16_t max_len,
                       uint16_t *len);

/* USB CDC is always listening while configured; kept for the shared link
 * interface. Returns 0 on success. */
int usb_serial_start_receive(usb_serial_t *usb);