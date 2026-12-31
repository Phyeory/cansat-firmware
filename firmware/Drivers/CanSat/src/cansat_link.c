#include "cansat_link.h"

#include <stddef.h>

static int radio_ready(void *device)
{
  radio_t *radio = (radio_t *)device;
  return ((radio != NULL) && (radio->spi != NULL)) ? 1 : 0;
}

static int radio_send_adapter(void *device, const uint8_t *data, uint16_t len)
{
  return radio_send((radio_t *)device, data, len);
}

static int radio_receive_adapter(void *device,
                                 uint8_t *data,
                                 uint16_t max_len,
                                 uint16_t *len)
{
  return radio_receive((radio_t *)device, data, max_len, len);
}

static int radio_start_receive_adapter(void *device)
{
  return radio_start_receive((radio_t *)device);
}

static int usb_ready_adapter(void *device)
{
  return usb_serial_ready((const usb_serial_t *)device);
}

static int usb_send_adapter(void *device, const uint8_t *data, uint16_t len)
{
  return usb_serial_send((usb_serial_t *)device, data, len);
}

static int usb_receive_adapter(void *device,
                               uint8_t *data,
                               uint16_t max_len,
                               uint16_t *len)
{
  return usb_serial_receive((usb_serial_t *)device, data, max_len, len);
}

static int usb_start_receive_adapter(void *device)
{
  return usb_serial_start_receive((usb_serial_t *)device);
}

static void usb_service_adapter(void *device)
{
  usb_serial_service((usb_serial_t *)device);
}

static int add_endpoint(cansat_link_t *link, const cansat_link_endpoint_t *ep)
{
  if ((link == NULL) || (ep == NULL) || (ep->device == NULL) ||
      (link->count >= CANSAT_LINK_MAX_ENDPOINTS))
  {
    return -1;
  }
  link->endpoints[link->count] = *ep;
  link->count++;
  return 0;
}

void cansat_link_init(cansat_link_t *link)
{
  if (link == NULL)
  {
    return;
  }
  link->count = 0U;
}

int cansat_link_add_radio(cansat_link_t *link, radio_t *radio)
{
  cansat_link_endpoint_t endpoint = {
      .ready = radio_ready,
      .send = radio_send_adapter,
      .receive = radio_receive_adapter,
      .start_receive = radio_start_receive_adapter,
      .service = NULL,
      .device = radio,
  };
  return add_endpoint(link, &endpoint);
}

int cansat_link_add_usb(cansat_link_t *link, usb_serial_t *usb)
{
  cansat_link_endpoint_t endpoint = {
      .ready = usb_ready_adapter,
      .send = usb_send_adapter,
      .receive = usb_receive_adapter,
      .start_receive = usb_start_receive_adapter,
      .service = usb_service_adapter,
      .device = usb,
  };
  return add_endpoint(link, &endpoint);
}

int cansat_link_send(cansat_link_t *link, const uint8_t *data, uint16_t len)
{
  if ((link == NULL) || (data == NULL) || (len == 0U))
  {
    return -1;
  }

  uint8_t sent = 0U;
  for (uint8_t i = 0U; i < link->count; i++)
  {
    const cansat_link_endpoint_t *ep = &link->endpoints[i];
    if ((ep->ready != NULL) && (ep->ready(ep->device) == 0))
    {
      continue;
    }
    if ((ep->send != NULL) && (ep->send(ep->device, data, len) == 0))
    {
      sent = 1U;
    }
  }
  return (sent != 0U) ? 0 : -1;
}

int cansat_link_receive(cansat_link_t *link,
                        uint8_t *data,
                        uint16_t max_len,
                        uint16_t *len)
{
  if ((link == NULL) || (data == NULL) || (len == NULL) || (max_len == 0U))
  {
    return -1;
  }

  for (uint8_t i = 0U; i < link->count; i++)
  {
    const cansat_link_endpoint_t *ep = &link->endpoints[i];
    if ((ep->ready != NULL) && (ep->ready(ep->device) == 0))
    {
      continue;
    }
    if ((ep->receive != NULL) &&
        (ep->receive(ep->device, data, max_len, len) == 1))
    {
      return 1;
    }
  }
  return 0;
}

int cansat_link_start_receive(cansat_link_t *link)
{
  if (link == NULL)
  {
    return -1;
  }

  int result = 0;
  for (uint8_t i = 0U; i < link->count; i++)
  {
    const cansat_link_endpoint_t *ep = &link->endpoints[i];
    if ((ep->ready != NULL) && (ep->ready(ep->device) == 0))
    {
      continue;
    }
    if ((ep->start_receive != NULL) &&
        (ep->start_receive(ep->device) != 0))
    {
      result = -1;
    }
  }
  return result;
}

void cansat_link_service(cansat_link_t *link)
{
  if (link == NULL)
  {
    return;
  }
  for (uint8_t i = 0U; i < link->count; i++)
  {
    const cansat_link_endpoint_t *ep = &link->endpoints[i];
    if (ep->service != NULL)
    {
      ep->service(ep->device);
    }
  }
}