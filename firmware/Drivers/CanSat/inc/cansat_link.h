#pragma once

#include "radio.h"
#include "usb_serial.h"

#include <stdint.h>

/* One outbound/inbound protocol link, independent of whether the bytes travel
 * over the SX127x radio or the USB CDC serial port. */
#define CANSAT_LINK_MAX_ENDPOINTS 2U

typedef struct
{
  int (*ready)(void *device);
  int (*send)(void *device, const uint8_t *data, uint16_t len);
  int (*receive)(void *device,
                 uint8_t *data,
                 uint16_t max_len,
                 uint16_t *len);
  int (*start_receive)(void *device);
  void (*service)(void *device);
  void *device;
} cansat_link_endpoint_t;

typedef struct
{
  cansat_link_endpoint_t endpoints[CANSAT_LINK_MAX_ENDPOINTS];
  uint8_t count;
} cansat_link_t;

void cansat_link_init(cansat_link_t *link);
int cansat_link_add_radio(cansat_link_t *link, radio_t *radio);
int cansat_link_add_usb(cansat_link_t *link, usb_serial_t *usb);

/* Send the same packet on every ready endpoint. Returns 0 when at least one
 * endpoint accepted it, -1 otherwise. */
int cansat_link_send(cansat_link_t *link, const uint8_t *data, uint16_t len);

/* Poll every ready endpoint for one inbound packet. Returns 1 on a packet,
 * 0 when none is waiting, -1 for invalid arguments. */
int cansat_link_receive(cansat_link_t *link,
                        uint8_t *data,
                        uint16_t max_len,
                        uint16_t *len);

/* Put every ready endpoint back into receive mode. */
int cansat_link_start_receive(cansat_link_t *link);

/* Let every endpoint advance its own queued work (USB TX chunks). */
void cansat_link_service(cansat_link_t *link);