#include "usb_serial.h"

#include <stddef.h>
#include <string.h>

#define USB_SERIAL_EP0_OUT             0x00U
#define USB_SERIAL_EP0_IN              0x80U
#define USB_SERIAL_CDC_OUT             0x01U
#define USB_SERIAL_CDC_IN              0x81U
#define USB_SERIAL_CDC_CMD             0x82U
#define USB_SERIAL_CDC_OUT_INDEX       (USB_SERIAL_CDC_OUT & 0x7FU)
#define USB_SERIAL_CDC_IN_INDEX        (USB_SERIAL_CDC_IN & 0x7FU)

#define USB_PMA_EP0_OUT                0x40U
#define USB_PMA_EP0_IN                 0x80U
#define USB_PMA_CDC_OUT                0xC0U
#define USB_PMA_CDC_IN                 0x100U
#define USB_PMA_CDC_CMD                0x140U

#define USB_CDC_CMD_SIZE               8U

#define USB_EP0_STATE_IDLE             0U
#define USB_EP0_STATE_IN_DATA          1U
#define USB_EP0_STATE_OUT_DATA         2U

#define USB_REQUEST_STANDARD           0x00U
#define USB_REQUEST_CLASS              0x20U
#define USB_REQUEST_TYPE_MASK          0x60U
#define USB_REQUEST_IN                 0x80U

#define USB_REQ_GET_STATUS             0x00U
#define USB_REQ_CLEAR_FEATURE          0x01U
#define USB_REQ_SET_FEATURE            0x03U
#define USB_REQ_SET_ADDRESS            0x05U
#define USB_REQ_GET_DESCRIPTOR         0x06U
#define USB_REQ_GET_CONFIGURATION      0x08U
#define USB_REQ_SET_CONFIGURATION      0x09U
#define USB_REQ_GET_INTERFACE          0x0AU
#define USB_REQ_SET_INTERFACE          0x0BU
#define USB_REQ_SET_LINE_CODING        0x20U
#define USB_REQ_GET_LINE_CODING        0x21U
#define USB_REQ_SET_CONTROL_LINE_STATE 0x22U

#define USB_DESC_DEVICE                0x01U
#define USB_DESC_CONFIGURATION         0x02U
#define USB_DESC_STRING                0x03U

static const uint8_t device_descriptor[] = {
    0x12U, 0x01U, 0x00U, 0x02U, 0x02U, 0x02U, 0x00U, USB_SERIAL_PACKET_SIZE,
    0x83U, 0x04U, /* VID 0x0483 */
    0x40U, 0x57U, /* PID 0x5740 */
    0x00U, 0x02U, /* bcdDevice 2.00 */
    0x01U,        /* manufacturer string */
    0x02U,        /* product string */
    0x03U,        /* serial string */
    0x01U         /* one configuration */
};

static const uint8_t configuration_descriptor[] = {
    0x09U, 0x02U, 0x43U, 0x00U, 0x02U, 0x01U, 0x00U, 0x80U, 0x32U,
    /* Interface 0: CDC communication */
    0x09U, 0x04U, 0x00U, 0x00U, 0x01U, 0x02U, 0x02U, 0x01U, 0x00U,
    /* Header functional descriptor */
    0x05U, 0x24U, 0x00U, 0x10U, 0x01U,
    /* Call management functional descriptor */
    0x05U, 0x24U, 0x01U, 0x00U, 0x01U,
    /* ACM functional descriptor */
    0x04U, 0x24U, 0x02U, 0x02U,
    /* Union functional descriptor */
    0x05U, 0x24U, 0x06U, 0x00U, 0x01U,
    /* Notification endpoint: interrupt IN, 8 bytes */
    0x07U, 0x05U, USB_SERIAL_CDC_CMD, 0x03U, USB_CDC_CMD_SIZE, 0x00U, 0x10U,
    /* Interface 1: CDC data */
    0x09U, 0x04U, 0x01U, 0x00U, 0x02U, 0x0AU, 0x00U, 0x00U, 0x00U,
    /* Bulk IN endpoint */
    0x07U, 0x05U, USB_SERIAL_CDC_IN, 0x02U, USB_SERIAL_PACKET_SIZE, 0x00U, 0x00U,
    /* Bulk OUT endpoint */
    0x07U, 0x05U, USB_SERIAL_CDC_OUT, 0x02U, USB_SERIAL_PACKET_SIZE, 0x00U, 0x00U
};

static const char *const string_descriptors[] = {
    "", /* index 0 is the language descriptor */
    "Atratus Aerospace",
    "CanSat",
    "0001"
};

static usb_serial_t *active_usb;
static uint8_t ep0_status_buffer[2];
static uint8_t ep0_config_buffer[1];

static void reset_queues(usb_serial_t *usb)
{
  usb->tx_head = 0U;
  usb->tx_tail = 0U;
  usb->tx_count = 0U;
  usb->tx_busy = 0U;
  usb->rx_head = 0U;
  usb->rx_tail = 0U;
  usb->rx_count = 0U;
}

static void kick_tx(usb_serial_t *usb)
{
  if ((usb == NULL) || (usb->configured == 0U) || (usb->tx_busy != 0U) ||
      (usb->tx_count == 0U))
  {
    return;
  }

  uint16_t chunk = usb->tx_count;
  uint16_t until_end = (uint16_t)(USB_SERIAL_TX_BUFFER_SIZE - usb->tx_tail);
  if (chunk > USB_SERIAL_PACKET_SIZE)
  {
    chunk = USB_SERIAL_PACKET_SIZE;
  }
  if (chunk > until_end)
  {
    chunk = until_end;
  }

  if (HAL_PCD_EP_Transmit(usb->pcd,
                          USB_SERIAL_CDC_IN,
                          &usb->tx_buffer[usb->tx_tail],
                          chunk) == HAL_OK)
  {
    usb->tx_tail = (uint16_t)((usb->tx_tail + chunk) % USB_SERIAL_TX_BUFFER_SIZE);
    usb->tx_count = (uint16_t)(usb->tx_count - chunk);
    usb->tx_busy = 1U;
  }
}

static void ep0_send_status(usb_serial_t *usb)
{
  usb->ep0_state = USB_EP0_STATE_IDLE;
  (void)HAL_PCD_EP_Transmit(usb->pcd, USB_SERIAL_EP0_IN, NULL, 0U);
}

static void ep0_send_next(usb_serial_t *usb)
{
  uint16_t remaining = (uint16_t)(usb->ep0_length - usb->ep0_sent);
  uint16_t chunk = (remaining > USB_SERIAL_PACKET_SIZE)
                       ? USB_SERIAL_PACKET_SIZE
                       : remaining;

  if (chunk == 0U)
  {
    /* Data stage complete: prepare the status OUT stage. */
    usb->ep0_state = USB_EP0_STATE_IDLE;
    (void)HAL_PCD_EP_Receive(usb->pcd, USB_SERIAL_EP0_OUT, NULL, 0U);
    return;
  }

  usb->ep0_state = USB_EP0_STATE_IN_DATA;
  if (HAL_PCD_EP_Transmit(usb->pcd,
                         USB_SERIAL_EP0_IN,
                         &usb->ep0_buffer[usb->ep0_sent],
                         chunk) == HAL_OK)
  {
    usb->ep0_sent = (uint16_t)(usb->ep0_sent + chunk);
  }
}

static void ep0_send_data(usb_serial_t *usb, const uint8_t *data, uint16_t len)
{
  if (len > USB_SERIAL_CONTROL_BUFFER_SIZE)
  {
    len = USB_SERIAL_CONTROL_BUFFER_SIZE;
  }
  memcpy(usb->ep0_buffer, data, len);
  usb->ep0_length = len;
  usb->ep0_sent = 0U;
  ep0_send_next(usb);
}

static void ep0_send_descriptor(usb_serial_t *usb,
                                const uint8_t *data,
                                uint16_t data_len,
                                uint16_t requested)
{
  uint16_t len = (requested < data_len) ? requested : data_len;
  ep0_send_data(usb, data, len);
}

static uint16_t build_string_descriptor(uint8_t *out, const char *text)
{
  uint16_t text_len = (uint16_t)strlen(text);
  if (text_len > 31U)
  {
    text_len = 31U;
  }
  out[0] = (uint8_t)(2U + (2U * text_len));
  out[1] = USB_DESC_STRING;
  for (uint16_t i = 0U; i < text_len; i++)
  {
    out[2U + (2U * i)] = (uint8_t)text[i];
    out[3U + (2U * i)] = 0U;
  }
  return (uint16_t)(2U + (2U * text_len));
}

static void stall_ep0(usb_serial_t *usb)
{
  usb->ep0_state = USB_EP0_STATE_IDLE;
  (void)HAL_PCD_EP_SetStall(usb->pcd, USB_SERIAL_EP0_IN);
  (void)HAL_PCD_EP_SetStall(usb->pcd, USB_SERIAL_EP0_OUT);
}

static void open_data_endpoints(usb_serial_t *usb)
{
  (void)HAL_PCD_EP_Open(usb->pcd, USB_SERIAL_CDC_CMD,
                        USB_CDC_CMD_SIZE, EP_TYPE_INTR);
  (void)HAL_PCD_EP_Open(usb->pcd, USB_SERIAL_CDC_IN,
                        USB_SERIAL_PACKET_SIZE, EP_TYPE_BULK);
  (void)HAL_PCD_EP_Open(usb->pcd, USB_SERIAL_CDC_OUT,
                        USB_SERIAL_PACKET_SIZE, EP_TYPE_BULK);
  (void)HAL_PCD_EP_Receive(usb->pcd, USB_SERIAL_CDC_OUT,
                           usb->rx_packet, USB_SERIAL_PACKET_SIZE);
}

static void handle_get_descriptor(usb_serial_t *usb,
                                  uint8_t descriptor_type,
                                  uint8_t index,
                                  uint16_t length)
{
  if (descriptor_type == USB_DESC_DEVICE)
  {
    ep0_send_descriptor(usb, device_descriptor,
                        (uint16_t)sizeof(device_descriptor), length);
    return;
  }
  if (descriptor_type == USB_DESC_CONFIGURATION)
  {
    ep0_send_descriptor(usb, configuration_descriptor,
                        (uint16_t)sizeof(configuration_descriptor), length);
    return;
  }
  if (descriptor_type == USB_DESC_STRING)
  {
    if (index == 0U)
    {
      static const uint8_t language[] = {0x04U, 0x03U, 0x09U, 0x04U};
      ep0_send_descriptor(usb, language, (uint16_t)sizeof(language), length);
      return;
    }
    if (index < (uint8_t)(sizeof(string_descriptors) /
                          sizeof(string_descriptors[0])))
    {
      uint8_t buffer[64];
      uint16_t len = build_string_descriptor(buffer, string_descriptors[index]);
      ep0_send_descriptor(usb, buffer, len, length);
      return;
    }
  }
  stall_ep0(usb);
}

static void handle_standard_request(usb_serial_t *usb,
                                    uint8_t request_type,
                                    uint8_t request,
                                    uint16_t value,
                                    uint16_t length)
{
  if ((request_type & USB_REQUEST_IN) != 0U)
  {
    switch (request)
    {
    case USB_REQ_GET_DESCRIPTOR:
      handle_get_descriptor(usb,
                            (uint8_t)(value >> 8),
                            (uint8_t)(value & 0xFFU),
                            length);
      break;
    case USB_REQ_GET_CONFIGURATION:
      ep0_config_buffer[0] = usb->configured;
      ep0_send_data(usb, ep0_config_buffer, 1U);
      break;
    case USB_REQ_GET_STATUS:
      ep0_status_buffer[0] = 0U;
      ep0_status_buffer[1] = 0U;
      ep0_send_data(usb, ep0_status_buffer, 2U);
      break;
    case USB_REQ_GET_INTERFACE:
      ep0_config_buffer[0] = 0U;
      ep0_send_data(usb, ep0_config_buffer, 1U);
      break;
    default:
      stall_ep0(usb);
      break;
    }
    return;
  }

  switch (request)
  {
  case USB_REQ_SET_ADDRESS:
    (void)HAL_PCD_SetAddress(usb->pcd, (uint8_t)(value & 0x7FU));
    ep0_send_status(usb);
    break;
  case USB_REQ_SET_CONFIGURATION:
    if ((value & 0xFFU) == 1U)
    {
      reset_queues(usb);
      open_data_endpoints(usb);
      usb->configured = 1U;
      kick_tx(usb);
    }
    else
    {
      usb->configured = 0U;
      reset_queues(usb);
    }
    ep0_send_status(usb);
    break;
  case USB_REQ_SET_INTERFACE:
  case USB_REQ_SET_FEATURE:
  case USB_REQ_CLEAR_FEATURE:
    ep0_send_status(usb);
    break;
  default:
    stall_ep0(usb);
    break;
  }
}

static void handle_class_request(usb_serial_t *usb,
                                 uint8_t request_type,
                                 uint8_t request,
                                 uint16_t value,
                                 uint16_t length)
{
  if ((request_type & USB_REQUEST_IN) != 0U)
  {
    if (request == USB_REQ_GET_LINE_CODING)
    {
      ep0_send_data(usb, usb->line_coding, 7U);
    }
    else
    {
      stall_ep0(usb);
    }
    return;
  }

  switch (request)
  {
  case USB_REQ_SET_LINE_CODING:
    if ((length == 0U) || (length > USB_SERIAL_PACKET_SIZE))
    {
      stall_ep0(usb);
      break;
    }
    usb->ep0_state = USB_EP0_STATE_OUT_DATA;
    (void)HAL_PCD_EP_Receive(usb->pcd, USB_SERIAL_EP0_OUT,
                             usb->ep0_rx_buffer, length);
    break;
  case USB_REQ_SET_CONTROL_LINE_STATE:
    usb->control_line_state = (uint8_t)(value & 0xFFU);
    ep0_send_status(usb);
    break;
  default:
    stall_ep0(usb);
    break;
  }
}

int usb_serial_init(usb_serial_t *usb, PCD_HandleTypeDef *pcd)
{
  if ((usb == NULL) || (pcd == NULL))
  {
    return -1;
  }

  memset(usb, 0, sizeof(*usb));
  usb->pcd = pcd;
  /* 115200 baud, 1 stop bit, no parity, 8 data bits. */
  usb->line_coding[0] = 0x00U;
  usb->line_coding[1] = 0xC2U;
  usb->line_coding[2] = 0x01U;
  usb->line_coding[3] = 0x00U;
  usb->line_coding[4] = 0x00U;
  usb->line_coding[5] = 0x00U;
  usb->line_coding[6] = 0x08U;

  (void)HAL_PCDEx_PMAConfig(pcd, USB_SERIAL_EP0_OUT,
                            PCD_SNG_BUF, USB_PMA_EP0_OUT);
  (void)HAL_PCDEx_PMAConfig(pcd, USB_SERIAL_EP0_IN,
                            PCD_SNG_BUF, USB_PMA_EP0_IN);
  (void)HAL_PCDEx_PMAConfig(pcd, USB_SERIAL_CDC_OUT,
                            PCD_SNG_BUF, USB_PMA_CDC_OUT);
  (void)HAL_PCDEx_PMAConfig(pcd, USB_SERIAL_CDC_IN,
                            PCD_SNG_BUF, USB_PMA_CDC_IN);
  (void)HAL_PCDEx_PMAConfig(pcd, USB_SERIAL_CDC_CMD,
                            PCD_SNG_BUF, USB_PMA_CDC_CMD);

  active_usb = usb;
  if (HAL_PCD_Start(pcd) != HAL_OK)
  {
    active_usb = NULL;
    return -1;
  }
  usb->initialized = 1U;
  return 0;
}

void usb_serial_service(usb_serial_t *usb)
{
  if (usb != NULL)
  {
    kick_tx(usb);
  }
}

int usb_serial_ready(const usb_serial_t *usb)
{
  return ((usb != NULL) && (usb->initialized != 0U) &&
          (usb->configured != 0U)) ? 1 : 0;
}

int usb_serial_send(usb_serial_t *usb, const uint8_t *data, uint16_t len)
{
  if ((usb == NULL) || (data == NULL) || (len == 0U) ||
      (usb_serial_ready(usb) == 0))
  {
    return -1;
  }
  if ((uint32_t)usb->tx_count + (uint32_t)len > USB_SERIAL_TX_BUFFER_SIZE)
  {
    return -1;
  }

  uint16_t space_to_end = (uint16_t)(USB_SERIAL_TX_BUFFER_SIZE - usb->tx_head);
  uint16_t first = (len < space_to_end) ? len : space_to_end;
  memcpy(&usb->tx_buffer[usb->tx_head], data, first);
  if (first < len)
  {
    memcpy(usb->tx_buffer, &data[first], (uint16_t)(len - first));
  }
  usb->tx_head = (uint16_t)((usb->tx_head + len) % USB_SERIAL_TX_BUFFER_SIZE);
  usb->tx_count = (uint16_t)(usb->tx_count + len);
  kick_tx(usb);
  return 0;
}

int usb_serial_receive(usb_serial_t *usb,
                       uint8_t *data,
                       uint16_t max_len,
                       uint16_t *len)
{
  if ((usb == NULL) || (data == NULL) || (len == NULL) || (max_len == 0U))
  {
    return -1;
  }

  *len = 0U;
  if (usb->rx_count == 0U)
  {
    return 0;
  }

  uint8_t count = usb->rx_lengths[usb->rx_tail];
  if (count > max_len)
  {
    count = (uint8_t)max_len;
  }
  memcpy(data, usb->rx_queue[usb->rx_tail], count);
  *len = count;
  usb->rx_tail = (uint8_t)((usb->rx_tail + 1U) % USB_SERIAL_RX_QUEUE_SIZE);
  usb->rx_count--;
  return 1;
}

int usb_serial_start_receive(usb_serial_t *usb)
{
  return (usb != NULL) ? 0 : -1;
}

void HAL_PCD_SetupStageCallback(PCD_HandleTypeDef *hpcd)
{
  usb_serial_t *usb = active_usb;
  if ((usb == NULL) || (usb->pcd != hpcd))
  {
    return;
  }

  const uint8_t *setup = (const uint8_t *)hpcd->Setup;
  uint8_t request_type = setup[0];
  uint8_t request = setup[1];
  uint16_t value = (uint16_t)((uint16_t)setup[2] |
                              ((uint16_t)setup[3] << 8));
  uint16_t length = (uint16_t)((uint16_t)setup[6] |
                               ((uint16_t)setup[7] << 8));

  usb->ep0_state = USB_EP0_STATE_IDLE;
  (void)HAL_PCD_EP_ClrStall(hpcd, USB_SERIAL_EP0_IN);
  (void)HAL_PCD_EP_ClrStall(hpcd, USB_SERIAL_EP0_OUT);

  if ((request_type & USB_REQUEST_TYPE_MASK) == USB_REQUEST_STANDARD)
  {
    handle_standard_request(usb, request_type, request, value, length);
  }
  else if ((request_type & USB_REQUEST_TYPE_MASK) == USB_REQUEST_CLASS)
  {
    handle_class_request(usb, request_type, request, value, length);
  }
  else
  {
    stall_ep0(usb);
  }
}

void HAL_PCD_DataInStageCallback(PCD_HandleTypeDef *hpcd, uint8_t epnum)
{
  usb_serial_t *usb = active_usb;
  if ((usb == NULL) || (usb->pcd != hpcd))
  {
    return;
  }

  if (epnum == 0U)
  {
    if (usb->ep0_state == USB_EP0_STATE_IN_DATA)
    {
      ep0_send_next(usb);
    }
    return;
  }
  if (epnum == USB_SERIAL_CDC_IN_INDEX)
  {
    usb->tx_busy = 0U;
  }
}

void HAL_PCD_DataOutStageCallback(PCD_HandleTypeDef *hpcd, uint8_t epnum)
{
  usb_serial_t *usb = active_usb;
  if ((usb == NULL) || (usb->pcd != hpcd))
  {
    return;
  }

  if (epnum == 0U)
  {
    if (usb->ep0_state == USB_EP0_STATE_OUT_DATA)
    {
      uint32_t count = HAL_PCD_EP_GetRxCount(hpcd, USB_SERIAL_EP0_OUT);
      if ((count >= 7U) && (usb->ep0_state == USB_EP0_STATE_OUT_DATA))
      {
        memcpy(usb->line_coding, usb->ep0_rx_buffer, 7U);
      }
      ep0_send_status(usb);
    }
    return;
  }

  if (epnum == USB_SERIAL_CDC_OUT_INDEX)
  {
    uint32_t count = HAL_PCD_EP_GetRxCount(hpcd, USB_SERIAL_CDC_OUT);
    if ((count > 0U) && (count <= USB_SERIAL_PACKET_SIZE) &&
        (usb->rx_count < USB_SERIAL_RX_QUEUE_SIZE))
    {
      memcpy(usb->rx_queue[usb->rx_head], usb->rx_packet, count);
      usb->rx_lengths[usb->rx_head] = (uint8_t)count;
      usb->rx_head = (uint8_t)((usb->rx_head + 1U) % USB_SERIAL_RX_QUEUE_SIZE);
      usb->rx_count++;
    }
    (void)HAL_PCD_EP_Receive(hpcd, USB_SERIAL_CDC_OUT,
                             usb->rx_packet, USB_SERIAL_PACKET_SIZE);
  }
}

void HAL_PCD_ResetCallback(PCD_HandleTypeDef *hpcd)
{
  usb_serial_t *usb = active_usb;
  if ((usb == NULL) || (usb->pcd != hpcd))
  {
    return;
  }

  usb->configured = 0U;
  usb->connected = 1U;
  usb->ep0_state = USB_EP0_STATE_IDLE;
  reset_queues(usb);
  (void)HAL_PCD_EP_Open(hpcd, USB_SERIAL_EP0_OUT,
                        USB_SERIAL_PACKET_SIZE, EP_TYPE_CTRL);
  (void)HAL_PCD_EP_Open(hpcd, USB_SERIAL_EP0_IN,
                        USB_SERIAL_PACKET_SIZE, EP_TYPE_CTRL);
}

void HAL_PCD_ConnectCallback(PCD_HandleTypeDef *hpcd)
{
  usb_serial_t *usb = active_usb;
  if ((usb != NULL) && (usb->pcd == hpcd))
  {
    usb->connected = 1U;
  }
}

void HAL_PCD_DisconnectCallback(PCD_HandleTypeDef *hpcd)
{
  usb_serial_t *usb = active_usb;
  if ((usb != NULL) && (usb->pcd == hpcd))
  {
    usb->connected = 0U;
    usb->configured = 0U;
  }
}