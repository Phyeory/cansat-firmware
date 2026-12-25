#include "test_support.h"
#include "tests.h"

#include "max_m10s.h"
#include "radio.h"

#include <string.h>

static void feed_sentence(max_m10s_t *gnss, const char *sentence)
{
  while (*sentence != '\0')
  {
    gnss->rx_buffer[gnss->rx_head] = (uint8_t)*sentence;
    gnss->rx_head = (uint16_t)((gnss->rx_head + 1U) %
                               MAX_M10S_RX_BUFFER_SIZE);
    sentence++;
  }
}

static double absolute(double value)
{
  return (value < 0.0) ? -value : value;
}

int test_gnss_freshness(void)
{
  max_m10s_t gnss;
  memset(&gnss, 0, sizeof(gnss));

  TEST_ASSERT(max_m10s_is_fresh(NULL, 100U, 2000U) == 0);
  TEST_ASSERT(max_m10s_is_fresh(&gnss, 100U, 2000U) == 0);
  gnss.fix = 1U;
  gnss.last_update_ms = 100U;
  TEST_ASSERT(max_m10s_is_fresh(&gnss, 500U, 2000U) == 1);
  TEST_ASSERT(max_m10s_is_fresh(&gnss, 2100U, 2000U) == 1);
  TEST_ASSERT(max_m10s_is_fresh(&gnss, 2101U, 2000U) == 0);
  gnss.last_update_ms = 0xFFFFFF00U;
  TEST_ASSERT(max_m10s_is_fresh(&gnss, 100U, 2000U) == 1);
  TEST_ASSERT(max_m10s_is_fresh(&gnss, 1744U, 2000U) == 1);
  TEST_ASSERT(max_m10s_is_fresh(&gnss, 1745U, 2000U) == 0);

  memset(&gnss, 0, sizeof(gnss));
  gnss.fix = 1U;
  gnss.sats = 9U;
  gnss.last_update_ms = 0U;
  fake_hal.tick = 3000U;
  TEST_ASSERT(max_m10s_poll(&gnss) == 0);
  TEST_ASSERT(gnss.fix == 0U);
  TEST_ASSERT(gnss.sats == 0U);
  TEST_ASSERT(max_m10s_poll(NULL) == -1);

  memset(&gnss, 0, sizeof(gnss));
  fake_hal.tick = 1000U;
  feed_sentence(&gnss,
      "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47\r\n");
  feed_sentence(&gnss,
      "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A\r\n");
  TEST_ASSERT(max_m10s_poll(&gnss) == 1);
  TEST_ASSERT(gnss.fix == 1U);
  TEST_ASSERT(gnss.sats == 8U);
  TEST_ASSERT(gnss.last_update_ms == 1000U);
  TEST_ASSERT(gnss.updated == 0U);
  TEST_ASSERT(absolute(gnss.alt_m - 545.4f) < 0.01);
  TEST_ASSERT(absolute(gnss.lat_deg - (48.0 + 7.038 / 60.0)) < 0.0001);
  TEST_ASSERT(absolute(gnss.lon_deg - (11.0 + 31.0 / 60.0)) < 0.0001);
  TEST_ASSERT(max_m10s_poll(&gnss) == 0);

  fake_hal.tick = 4000U;
  TEST_ASSERT(max_m10s_poll(&gnss) == 0);
  TEST_ASSERT(gnss.fix == 0U);
  TEST_ASSERT(gnss.sats == 0U);

  memset(&gnss, 0, sizeof(gnss));
  fake_hal.tick = 5000U;
  feed_sentence(&gnss,
      "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*00\r\n");
  TEST_ASSERT(max_m10s_poll(&gnss) == 0);
  TEST_ASSERT(gnss.fix == 0U);
  TEST_ASSERT(gnss.sats == 0U);
  TEST_ASSERT(gnss.updated == 0U);
  return 0;
}

int test_radio_init_send_and_errors(void)
{
  SPI_HandleTypeDef spi;
  GPIO_TypeDef cs;
  GPIO_TypeDef reset;
  radio_t radio;
  memset(&spi, 0, sizeof(spi));
  memset(&cs, 0, sizeof(cs));
  memset(&reset, 0, sizeof(reset));
  memset(&radio, 0, sizeof(radio));

  TEST_ASSERT(radio_init(NULL, &spi, &cs, 1U, &reset, 2U,
                         RADIO_DEFAULT_FREQUENCY_HZ,
                         RADIO_DEFAULT_POWER_DBM) == -1);
  TEST_ASSERT(radio_init(&radio, NULL, &cs, 1U, &reset, 2U,
                         RADIO_DEFAULT_FREQUENCY_HZ,
                         RADIO_DEFAULT_POWER_DBM) == -1);
  TEST_ASSERT(radio_init(&radio, &spi, NULL, 1U, &reset, 2U,
                         RADIO_DEFAULT_FREQUENCY_HZ,
                         RADIO_DEFAULT_POWER_DBM) == -1);
  TEST_ASSERT(radio_init(&radio, &spi, &cs, 0U, &reset, 2U,
                         RADIO_DEFAULT_FREQUENCY_HZ,
                         RADIO_DEFAULT_POWER_DBM) == -1);
  TEST_ASSERT(radio_init(&radio, &spi, &cs, 1U, NULL, 2U,
                         RADIO_DEFAULT_FREQUENCY_HZ,
                         RADIO_DEFAULT_POWER_DBM) == -1);
  TEST_ASSERT(radio_init(&radio, &spi, &cs, 1U, &reset, 0U,
                         RADIO_DEFAULT_FREQUENCY_HZ,
                         RADIO_DEFAULT_POWER_DBM) == -1);
  TEST_ASSERT(radio_init(&radio, &spi, &cs, 1U, &reset, 2U, 0U,
                         RADIO_DEFAULT_POWER_DBM) == -1);

  fake_hal.regs[0x42] = 0x11U;
  TEST_ASSERT(radio_init(&radio, &spi, &cs, 1U, &reset, 2U,
                         RADIO_DEFAULT_FREQUENCY_HZ,
                         RADIO_DEFAULT_POWER_DBM) == -1);
  fake_hal_reset();

  TEST_ASSERT(radio_init(&radio, &spi, &cs, 1U, &reset, 2U,
                         RADIO_DEFAULT_FREQUENCY_HZ,
                         RADIO_DEFAULT_POWER_DBM) == 0);
  TEST_ASSERT(fake_hal.regs[0x1D] == RADIO_MODEM_CONFIG_1_VALUE);
  TEST_ASSERT(fake_hal.regs[0x1E] == RADIO_MODEM_CONFIG_2_VALUE);
  TEST_ASSERT(fake_hal.regs[0x26] == RADIO_MODEM_CONFIG_3_VALUE);
  TEST_ASSERT(fake_hal.regs[0x39] == RADIO_SYNC_WORD_VALUE);
  TEST_ASSERT(fake_hal.regs[0x20] == 0x00U);
  TEST_ASSERT(fake_hal.regs[0x21] == 0x08U);
  TEST_ASSERT(fake_hal.regs[0x01] == 0x81U);
  uint32_t frf = (uint32_t)(((uint64_t)RADIO_DEFAULT_FREQUENCY_HZ *
                             524288ULL) / 32000000ULL);
  TEST_ASSERT(fake_hal.regs[0x06] == (uint8_t)(frf >> 16));
  TEST_ASSERT(fake_hal.regs[0x07] == (uint8_t)(frf >> 8));
  TEST_ASSERT(fake_hal.regs[0x08] == (uint8_t)frf);
  TEST_ASSERT(radio_check_config(&radio) == 0);

  uint8_t payload[5] = {1U, 2U, 3U, 4U, 5U};
  TEST_ASSERT(radio_send(NULL, payload, 5U) == -1);
  TEST_ASSERT(radio_send(&radio, NULL, 5U) == -1);
  TEST_ASSERT(radio_send(&radio, payload, 0U) == -1);
  TEST_ASSERT(radio_send(&radio, payload, 256U) == -1);
  TEST_ASSERT(radio_send(&radio, payload, 5U) == 0);
  TEST_ASSERT(fake_hal.last_tx_len == 5U);
  TEST_ASSERT(memcmp(fake_hal.last_tx, payload, 5U) == 0);
  TEST_ASSERT(fake_hal.regs[0x22] == 5U);
  TEST_ASSERT(fake_hal.regs[0x01] == 0x81U);

  fake_hal.spi_fail = 1U;
  TEST_ASSERT(radio_init(&radio, &spi, &cs, 1U, &reset, 2U,
                         RADIO_DEFAULT_FREQUENCY_HZ,
                         RADIO_DEFAULT_POWER_DBM) == -1);
  fake_hal_reset();
  fake_hal.spi_fail = 1U;
  TEST_ASSERT(radio_send(&radio, payload, 5U) == -1);
  fake_hal_reset();

  fake_hal.tick = 0U;
  fake_hal.tick_auto_increment = 1U;
  fake_hal.suppress_tx_done = 1U;
  TEST_ASSERT(radio_send(&radio, payload, 5U) == -1);
  fake_hal_reset();

  TEST_ASSERT(radio_init(&radio, &spi, &cs, 1U, &reset, 2U,
                         RADIO_DEFAULT_FREQUENCY_HZ, 50U) == 0);
  TEST_ASSERT(radio.power_dbm == 17U);
  TEST_ASSERT(radio_check_config(&radio) == 0);
  return 0;
}

int test_radio_check_config(void)
{
  SPI_HandleTypeDef spi;
  GPIO_TypeDef cs;
  GPIO_TypeDef reset;
  radio_t radio;
  memset(&spi, 0, sizeof(spi));
  memset(&cs, 0, sizeof(cs));
  memset(&reset, 0, sizeof(reset));
  memset(&radio, 0, sizeof(radio));

  TEST_ASSERT(radio_check_config(NULL) == -1);
  TEST_ASSERT(radio_check_config(&radio) == -1);
  TEST_ASSERT(radio_init(&radio, &spi, &cs, 1U, &reset, 2U,
                         RADIO_DEFAULT_FREQUENCY_HZ,
                         RADIO_DEFAULT_POWER_DBM) == 0);
  TEST_ASSERT(radio_check_config(&radio) == 0);

  fake_hal.regs[0x42] ^= 0x01U;
  TEST_ASSERT(radio_check_config(&radio) == -1);
  fake_hal.regs[0x42] ^= 0x01U;
  TEST_ASSERT(radio_check_config(&radio) == 0);

  static const uint8_t sensitive_regs[] = {
      0x06U, 0x07U, 0x08U, 0x09U, 0x01U,
      0x1DU, 0x1EU, 0x26U, 0x39U, 0x20U, 0x21U};
  for (size_t i = 0U; i < sizeof(sensitive_regs); i++)
  {
    uint8_t reg = sensitive_regs[i];
    fake_hal.regs[reg] ^= 0x01U;
    TEST_ASSERT(radio_check_config(&radio) == -1);
    fake_hal.regs[reg] ^= 0x01U;
    TEST_ASSERT(radio_check_config(&radio) == 0);
  }

  radio.frequency_hz = 433000000U;
  TEST_ASSERT(radio_check_config(&radio) == -1);
  radio.frequency_hz = 0U;
  TEST_ASSERT(radio_check_config(&radio) == -1);
  radio.frequency_hz = RADIO_DEFAULT_FREQUENCY_HZ;
  TEST_ASSERT(radio_check_config(&radio) == 0);
  radio.spi = NULL;
  TEST_ASSERT(radio_check_config(&radio) == -1);
  radio.spi = &spi;
  radio.cs_port = NULL;
  TEST_ASSERT(radio_check_config(&radio) == -1);
  return 0;
}
