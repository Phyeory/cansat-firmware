#include "test_support.h"
#include "tests.h"

#include "cansat_link.h"
#include "usb_serial.h"

#include <string.h>

static void setup_request(PCD_HandleTypeDef *pcd,
                          uint8_t request_type,
                          uint8_t request,
                          uint16_t value,
                          uint16_t index,
                          uint16_t length)
{
  uint8_t *setup = (uint8_t *)pcd->Setup;
  memset(pcd->Setup, 0, sizeof(pcd->Setup));
  setup[0] = request_type;
  setup[1] = request;
  setup[2] = (uint8_t)(value & 0xFFU);
  setup[3] = (uint8_t)((value >> 8) & 0xFFU);
  setup[4] = (uint8_t)(index & 0xFFU);
  setup[5] = (uint8_t)((index >> 8) & 0xFFU);
  setup[6] = (uint8_t)(length & 0xFFU);
  setup[7] = (uint8_t)((length >> 8) & 0xFFU);
}

static void configure_usb(usb_serial_t *usb, PCD_HandleTypeDef *pcd)
{
  setup_request(pcd, 0x00U, 0x09U, 1U, 0U, 0U);
  HAL_PCD_SetupStageCallback(pcd);
  (void)usb;
}

int test_usb_cdc_enumerates_and_moves_bytes(void)
{
  PCD_HandleTypeDef pcd;
  usb_serial_t usb;
  memset(&pcd, 0, sizeof(pcd));
  memset(&usb, 0, sizeof(usb));

  TEST_ASSERT(usb_serial_init(NULL, &pcd) == -1);
  TEST_ASSERT(usb_serial_init(&usb, NULL) == -1);
  TEST_ASSERT(usb_serial_init(&usb, &pcd) == 0);
  TEST_ASSERT(fake_hal.pcd_start_calls == 1U);
  TEST_ASSERT(fake_hal.pcd_pma_calls == 5U);
  TEST_ASSERT(usb_serial_ready(&usb) == 0);
  TEST_ASSERT(usb_serial_send(&usb, (const uint8_t *)"x", 1U) == -1);

  /* Bus reset opens the control endpoints. */
  HAL_PCD_ResetCallback(&pcd);
  TEST_ASSERT(fake_hal.pcd_open_calls == 2U);

  /* GET_DESCRIPTOR(device): 18-byte device descriptor. */
  setup_request(&pcd, 0x80U, 0x06U, 0x0100U, 0U, 18U);
  HAL_PCD_SetupStageCallback(&pcd);
  TEST_ASSERT(fake_hal.pcd_last_tx_ep == 0x80U);
  TEST_ASSERT(fake_hal.pcd_last_tx_len == 18U);
  TEST_ASSERT(fake_hal.pcd_last_tx[0] == 0x12U);
  TEST_ASSERT(fake_hal.pcd_last_tx[1] == 0x01U);
  HAL_PCD_DataInStageCallback(&pcd, 0U);
  TEST_ASSERT(fake_hal.pcd_last_rx_ep == 0x00U);
  TEST_ASSERT(fake_hal.pcd_last_rx_len == 0U);

  /* GET_DESCRIPTOR(configuration): 67 bytes spans two control packets. */
  setup_request(&pcd, 0x80U, 0x06U, 0x0200U, 0U, 67U);
  HAL_PCD_SetupStageCallback(&pcd);
  TEST_ASSERT(fake_hal.pcd_last_tx_ep == 0x80U);
  TEST_ASSERT(fake_hal.pcd_last_tx_len == 64U);
  HAL_PCD_DataInStageCallback(&pcd, 0U);
  TEST_ASSERT(fake_hal.pcd_last_tx_ep == 0x80U);
  TEST_ASSERT(fake_hal.pcd_last_tx_len == 3U);
  HAL_PCD_DataInStageCallback(&pcd, 0U);

  /* SET_CONFIGURATION(1): opens the CDC endpoints and arms bulk OUT. */
  uint32_t rx_calls_before = fake_hal.pcd_rx_calls;
  configure_usb(&usb, &pcd);
  TEST_ASSERT(usb_serial_ready(&usb) == 1);
  TEST_ASSERT(fake_hal.pcd_open_calls == 5U);
  TEST_ASSERT(fake_hal.pcd_rx_calls == rx_calls_before + 1U);
  TEST_ASSERT(fake_hal.pcd_last_rx_ep == 0x01U);

  /* Send 80 bytes: 64-byte chunk then the remainder after completion. */
  uint8_t payload[80];
  for (uint8_t i = 0U; i < 80U; i++)
  {
    payload[i] = (uint8_t)(i + 1U);
  }
  TEST_ASSERT(usb_serial_send(&usb, payload, 80U) == 0);
  TEST_ASSERT(fake_hal.pcd_last_tx_ep == 0x81U);
  TEST_ASSERT(fake_hal.pcd_last_tx_len == 64U);
  TEST_ASSERT(fake_hal.pcd_last_tx[63] == 64U);
  HAL_PCD_DataInStageCallback(&pcd, 1U);
  usb_serial_service(&usb);
  TEST_ASSERT(fake_hal.pcd_last_tx_len == 16U);
  TEST_ASSERT(fake_hal.pcd_last_tx[0] == 65U);
  HAL_PCD_DataInStageCallback(&pcd, 1U);

  /* Host writes a command packet on bulk OUT. */
  uint8_t command[5] = {0x43U, 0x53U, 0x01U, 0x02U, 0x00U};
  TEST_ASSERT(fake_hal.pcd_last_rx_buffer != NULL);
  memcpy(fake_hal.pcd_last_rx_buffer, command, 5U);
  fake_hal.pcd_rx_count = 5U;
  HAL_PCD_DataOutStageCallback(&pcd, 1U);
  uint8_t received[8];
  uint16_t received_len = 0U;
  TEST_ASSERT(usb_serial_receive(&usb, received, 8U, &received_len) == 1);
  TEST_ASSERT(received_len == 5U);
  TEST_ASSERT(memcmp(received, command, 5U) == 0);
  TEST_ASSERT(usb_serial_receive(&usb, received, 8U, &received_len) == 0);
  TEST_ASSERT(fake_hal.pcd_last_rx_ep == 0x01U); /* re-armed */

  /* CDC SET_LINE_CODING stores the host's 7-byte coding. */
  setup_request(&pcd, 0x21U, 0x20U, 0U, 0U, 7U);
  HAL_PCD_SetupStageCallback(&pcd);
  TEST_ASSERT(fake_hal.pcd_last_rx_ep == 0x00U);
  TEST_ASSERT(fake_hal.pcd_last_rx_len == 7U);
  uint8_t coding[7] = {0x00U, 0x20U, 0x4BU, 0x00U, 0x00U, 0x00U, 0x08U};
  memcpy(fake_hal.pcd_last_rx_buffer, coding, 7U);
  fake_hal.pcd_rx_count = 7U;
  HAL_PCD_DataOutStageCallback(&pcd, 0U);
  TEST_ASSERT(memcmp(usb.line_coding, coding, 7U) == 0);

  setup_request(&pcd, 0xA1U, 0x21U, 0U, 0U, 7U);
  HAL_PCD_SetupStageCallback(&pcd);
  TEST_ASSERT(fake_hal.pcd_last_tx_ep == 0x80U);
  TEST_ASSERT(fake_hal.pcd_last_tx_len == 7U);
  TEST_ASSERT(memcmp(fake_hal.pcd_last_tx, coding, 7U) == 0);

  /* Unsupported request stalls control endpoint 0. */
  uint32_t stalls = fake_hal.pcd_stall_calls;
  setup_request(&pcd, 0x80U, 0x06U, 0x0F00U, 0U, 8U);
  HAL_PCD_SetupStageCallback(&pcd);
  TEST_ASSERT(fake_hal.pcd_stall_calls > stalls);
  return 0;
}

int test_link_sends_same_packet_over_radio_and_usb(void)
{
  PCD_HandleTypeDef pcd;
  usb_serial_t usb;
  SPI_HandleTypeDef spi;
  GPIO_TypeDef cs;
  GPIO_TypeDef reset;
  radio_t radio;
  cansat_link_t link;
  memset(&pcd, 0, sizeof(pcd));
  memset(&usb, 0, sizeof(usb));
  memset(&spi, 0, sizeof(spi));
  memset(&cs, 0, sizeof(cs));
  memset(&reset, 0, sizeof(reset));
  memset(&radio, 0, sizeof(radio));
  memset(&link, 0, sizeof(link));

  TEST_ASSERT(usb_serial_init(&usb, &pcd) == 0);
  TEST_ASSERT(radio_init(&radio, &spi, &cs, 1U, &reset, 2U,
                         RADIO_DEFAULT_FREQUENCY_HZ,
                         RADIO_DEFAULT_POWER_DBM) == 0);
  configure_usb(&usb, &pcd);

  cansat_link_init(&link);
  TEST_ASSERT(cansat_link_add_radio(&link, &radio) == 0);
  TEST_ASSERT(cansat_link_add_usb(&link, &usb) == 0);
  TEST_ASSERT(cansat_link_add_usb(&link, &usb) == -1); /* table full */

  const uint8_t packet[4] = {0x43U, 0x53U, 0x01U, 0x02U};
  TEST_ASSERT(cansat_link_send(&link, packet, 4U) == 0);
  /* Radio payload reaches the SPI byte stream after its command byte. */
  TEST_ASSERT(fake_hal.last_tx_len >= 4U);
  TEST_ASSERT(memcmp(&fake_hal.last_tx[fake_hal.last_tx_len - 4U],
                     packet, 4U) == 0);
  /* The same packet was queued to the USB bulk IN endpoint. */
  TEST_ASSERT(fake_hal.pcd_last_tx_ep == 0x81U);
  TEST_ASSERT(fake_hal.pcd_last_tx_len == 4U);
  TEST_ASSERT(memcmp(fake_hal.pcd_last_tx, packet, 4U) == 0);
  return 0;
}