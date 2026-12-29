#include "radio.h"
#include "cansat_config.h"

#include <stddef.h>
#include <string.h>

#define SX127X_REG_FIFO                 0x00U
#define SX127X_REG_OP_MODE              0x01U
#define SX127X_REG_FRF_MSB              0x06U
#define SX127X_REG_FRF_MID              0x07U
#define SX127X_REG_FRF_LSB              0x08U
#define SX127X_REG_PA_CONFIG            0x09U
#define SX127X_REG_FIFO_ADDR_PTR        0x0DU
#define SX127X_REG_FIFO_TX_BASE_ADDR    0x0EU
#define SX127X_REG_FIFO_RX_CURRENT_ADDR 0x10U
#define SX127X_REG_IRQ_FLAGS            0x12U
#define SX127X_REG_RX_NB_BYTES          0x13U
#define SX127X_REG_MODEM_CONFIG_1       0x1DU
#define SX127X_REG_MODEM_CONFIG_2       0x1EU
#define SX127X_REG_PREAMBLE_MSB         0x20U
#define SX127X_REG_PREAMBLE_LSB         0x21U
#define SX127X_REG_PAYLOAD_LENGTH       0x22U
#define SX127X_REG_MODEM_CONFIG_3       0x26U
#define SX127X_REG_SYNC_WORD            0x39U
#define SX127X_REG_VERSION              0x42U

#define SX127X_MODE_SLEEP               0x00U
#define SX127X_MODE_STANDBY             0x01U
#define SX127X_MODE_TX                  0x03U
#define SX127X_MODE_RX_CONTINUOUS       0x05U
#define SX127X_LORA_BIT                 0x80U
#define SX127X_IRQ_TX_DONE              0x08U
#define SX127X_IRQ_CRC_ERR              0x20U
#define SX127X_IRQ_RX_DONE              0x40U
#define SX127X_VERSION_VALUE            0x12U
#define SX127X_MODEM_CONFIG_3_VALUE     0x04U
#define SX127X_PREAMBLE_LENGTH          0x08U

#define RADIO_SPI_TIMEOUT_MS            50U
#define RADIO_TX_TIMEOUT_MS             2000U
#define RADIO_MAX_PAYLOAD               255U

static int bandwidth_code(uint16_t bandwidth_khz, uint8_t *code)
{
  switch (bandwidth_khz)
  {
  case 125U:
    *code = 7U;
    return 0;
  case 250U:
    *code = 8U;
    return 0;
  case 500U:
    *code = 9U;
    return 0;
  default:
    return -1;
  }
}

static uint8_t coding_rate_code(const radio_settings_t *settings)
{
  return (uint8_t)(settings->coding_rate_den - 4U);
}

static uint8_t modem_config_1(const radio_settings_t *settings)
{
  uint8_t bw_code = 0U;
  (void)bandwidth_code(settings->bandwidth_khz, &bw_code);
  return (uint8_t)((uint8_t)(bw_code << 4) |
                   (uint8_t)(coding_rate_code(settings) << 1));
}

static uint8_t modem_config_2(const radio_settings_t *settings)
{
  uint8_t crc_bit = (settings->crc_on != 0U) ? 0x04U : 0x00U;
  return (uint8_t)((uint8_t)(settings->spreading_factor << 4) | crc_bit);
}

static uint8_t pa_config(uint8_t power_dbm)
{
  uint8_t output_power = (power_dbm > 2U) ? (uint8_t)(power_dbm - 2U) : 0U;
  if (output_power > 15U)
  {
    output_power = 15U;
  }
  return (uint8_t)(0x80U | 0x70U | output_power);
}

static uint32_t frequency_register(uint32_t frequency_hz)
{
  return (uint32_t)(((uint64_t)frequency_hz * 524288ULL) / 32000000ULL);
}

static int spi_transfer(radio_t *dev, const uint8_t *tx, uint8_t *rx, uint16_t len)
{
  return (HAL_SPI_TransmitReceive(dev->spi, (uint8_t *)tx, rx, len,
                                  RADIO_SPI_TIMEOUT_MS) == HAL_OK) ? 0 : -1;
}

static uint8_t read_reg(radio_t *dev, uint8_t reg)
{
  uint8_t tx[2] = {(uint8_t)(reg & 0x7FU), 0x00U};
  uint8_t rx[2] = {0U, 0U};

  HAL_GPIO_WritePin(dev->cs_port, dev->cs_pin, GPIO_PIN_RESET);
  (void)spi_transfer(dev, tx, rx, 2U);
  HAL_GPIO_WritePin(dev->cs_port, dev->cs_pin, GPIO_PIN_SET);
  return rx[1];
}

static int write_reg(radio_t *dev, uint8_t reg, uint8_t value)
{
  uint8_t tx[2] = {(uint8_t)(reg | 0x80U), value};
  uint8_t rx[2] = {0U, 0U};

  HAL_GPIO_WritePin(dev->cs_port, dev->cs_pin, GPIO_PIN_RESET);
  int result = spi_transfer(dev, tx, rx, 2U);
  HAL_GPIO_WritePin(dev->cs_port, dev->cs_pin, GPIO_PIN_SET);
  return result;
}

static int write_burst(radio_t *dev, uint8_t reg, const uint8_t *data, uint16_t len)
{
  uint8_t address = (uint8_t)(reg | 0x80U);

  HAL_GPIO_WritePin(dev->cs_port, dev->cs_pin, GPIO_PIN_RESET);
  HAL_StatusTypeDef status = HAL_SPI_Transmit(dev->spi, &address, 1U,
                                              RADIO_SPI_TIMEOUT_MS);
  if (status == HAL_OK)
  {
    status = HAL_SPI_Transmit(dev->spi, (uint8_t *)data, len,
                              RADIO_SPI_TIMEOUT_MS);
  }
  HAL_GPIO_WritePin(dev->cs_port, dev->cs_pin, GPIO_PIN_SET);
  return (status == HAL_OK) ? 0 : -1;
}

static int read_burst(radio_t *dev, uint8_t reg, uint8_t *data, uint16_t len)
{
  uint8_t tx[RADIO_MAX_PAYLOAD + 1U];
  uint8_t rx[RADIO_MAX_PAYLOAD + 1U];

  if ((data == NULL) || (len == 0U) || (len > RADIO_MAX_PAYLOAD))
  {
    return -1;
  }

  tx[0] = (uint8_t)(reg & 0x7FU);
  memset(&tx[1], 0, len);
  memset(rx, 0, (size_t)len + 1U);

  HAL_GPIO_WritePin(dev->cs_port, dev->cs_pin, GPIO_PIN_RESET);
  int result = spi_transfer(dev, tx, rx, (uint16_t)(len + 1U));
  HAL_GPIO_WritePin(dev->cs_port, dev->cs_pin, GPIO_PIN_SET);
  if (result != 0)
  {
    return -1;
  }
  memcpy(data, &rx[1], len);
  return 0;
}

void radio_default_settings(radio_settings_t *settings)
{
  if (settings == NULL)
  {
    return;
  }
  settings->frequency_hz = RADIO_DEFAULT_FREQUENCY_HZ;
  settings->power_dbm = RADIO_DEFAULT_POWER_DBM;
  settings->bandwidth_khz = RADIO_BANDWIDTH_KHZ;
  settings->spreading_factor = RADIO_SPREADING_FACTOR;
  settings->coding_rate_num = RADIO_CODING_RATE_NUM;
  settings->coding_rate_den = RADIO_CODING_RATE_DEN;
  settings->sync_word = RADIO_SYNC_WORD_VALUE;
  settings->crc_on = RADIO_CRC_ENABLED;
}

int radio_settings_supported(const radio_settings_t *settings)
{
  uint8_t bw_code = 0U;

  if ((settings == NULL) || (settings->frequency_hz == 0U) ||
      (settings->power_dbm > 17U) ||
      (bandwidth_code(settings->bandwidth_khz, &bw_code) != 0) ||
      (settings->spreading_factor < 7U) ||
      (settings->spreading_factor > 12U) ||
      (settings->coding_rate_num != 4U) ||
      (settings->coding_rate_den < 5U) ||
      (settings->coding_rate_den > 8U) ||
      (settings->crc_on > 1U))
  {
    return -1;
  }
  return 0;
}

float radio_airtime_ms(uint16_t payload_len, const radio_settings_t *settings)
{
  if ((settings == NULL) || (radio_settings_supported(settings) != 0))
  {
    return -1.0f;
  }

  uint32_t sf = settings->spreading_factor;
  uint32_t low_data_rate = ((sf >= 11U) && (settings->bandwidth_khz == 125U)) ? 1U : 0U;
  uint32_t crc_bytes = (settings->crc_on != 0U) ? 16U : 0U;
  int32_t numerator = (int32_t)(8U * (uint32_t)payload_len) -
                      (int32_t)(4U * sf) + 28 + (int32_t)crc_bytes;
  uint32_t denominator = 4U * (sf - 2U * low_data_rate);
  uint32_t blocks = 0U;
  if (numerator > 0)
  {
    blocks = (uint32_t)((numerator + (int32_t)denominator - 1) / (int32_t)denominator);
  }
  uint32_t coding_gain = 4U + (uint32_t)(settings->coding_rate_den -
                                          settings->coding_rate_num);
  uint32_t payload_symbols = 8U + blocks * coding_gain;
  float symbol_ms = (float)(1UL << sf) / (float)settings->bandwidth_khz;
  float preamble_symbols = (float)SX127X_PREAMBLE_LENGTH + 4.25f;
  return (preamble_symbols + (float)payload_symbols) * symbol_ms;
}

int radio_settings_uk_legal(const radio_settings_t *settings)
{
  if ((radio_settings_supported(settings) != 0) ||
      (settings->frequency_hz < RADIO_UK_MIN_FREQUENCY_HZ) ||
      (settings->frequency_hz > RADIO_UK_MAX_FREQUENCY_HZ) ||
      (settings->power_dbm > RADIO_UK_MAX_POWER_DBM))
  {
    return 0;
  }

  if (settings->power_dbm > RADIO_UK_LOW_POWER_DBM)
  {
    float airtime = radio_airtime_ms(RADIO_UK_TELEMETRY_PAYLOAD, settings);
    float duty_percent = airtime / (float)CANSAT_TELEMETRY_PERIOD_MS * 100.0f;
    if ((airtime < 0.0f) || (duty_percent > (float)RADIO_UK_MAX_DUTY_PERCENT))
    {
      return 0;
    }
  }
  return 1;
}

static int write_settings_registers(radio_t *dev, const radio_settings_t *settings)
{
  uint32_t frf = frequency_register(settings->frequency_hz);

  if (write_reg(dev, SX127X_REG_OP_MODE,
                SX127X_LORA_BIT | SX127X_MODE_STANDBY) != 0)
  {
    return -1;
  }
  if ((write_reg(dev, SX127X_REG_FRF_MSB, (uint8_t)(frf >> 16)) != 0) ||
      (write_reg(dev, SX127X_REG_FRF_MID, (uint8_t)(frf >> 8)) != 0) ||
      (write_reg(dev, SX127X_REG_FRF_LSB, (uint8_t)frf) != 0))
  {
    return -1;
  }
  if ((write_reg(dev, SX127X_REG_FIFO_TX_BASE_ADDR, 0x00U) != 0) ||
      (write_reg(dev, SX127X_REG_FIFO_ADDR_PTR, 0x00U) != 0) ||
      (write_reg(dev, SX127X_REG_SYNC_WORD, settings->sync_word) != 0) ||
      (write_reg(dev, SX127X_REG_MODEM_CONFIG_1,
                 modem_config_1(settings)) != 0) ||
      (write_reg(dev, SX127X_REG_MODEM_CONFIG_2,
                 modem_config_2(settings)) != 0) ||
      (write_reg(dev, SX127X_REG_MODEM_CONFIG_3,
                 SX127X_MODEM_CONFIG_3_VALUE) != 0) ||
      (write_reg(dev, SX127X_REG_PREAMBLE_MSB, 0x00U) != 0) ||
      (write_reg(dev, SX127X_REG_PREAMBLE_LSB,
                 SX127X_PREAMBLE_LENGTH) != 0) ||
      (write_reg(dev, SX127X_REG_PA_CONFIG,
                 pa_config(settings->power_dbm)) != 0))
  {
    return -1;
  }
  if ((write_reg(dev, SX127X_REG_IRQ_FLAGS, 0xFFU) != 0) ||
      (write_reg(dev, SX127X_REG_OP_MODE,
                 SX127X_LORA_BIT | SX127X_MODE_STANDBY) != 0))
  {
    return -1;
  }
  return 0;
}

static void store_settings(radio_t *dev, const radio_settings_t *settings)
{
  dev->frequency_hz = settings->frequency_hz;
  dev->power_dbm = settings->power_dbm;
  dev->bandwidth_khz = settings->bandwidth_khz;
  dev->spreading_factor = settings->spreading_factor;
  dev->coding_rate_num = settings->coding_rate_num;
  dev->coding_rate_den = settings->coding_rate_den;
  dev->sync_word = settings->sync_word;
  dev->crc_on = settings->crc_on;
}

int radio_init(radio_t *dev,
               SPI_HandleTypeDef *spi,
               GPIO_TypeDef *cs_port,
               uint16_t cs_pin,
               GPIO_TypeDef *reset_port,
               uint16_t reset_pin,
               uint32_t frequency_hz,
               uint8_t power_dbm)
{
  if ((dev == NULL) || (spi == NULL) || (cs_port == NULL) || (cs_pin == 0U) ||
      (reset_port == NULL) || (reset_pin == 0U) || (frequency_hz == 0U))
  {
    return -1;
  }

  memset(dev, 0, sizeof(*dev));
  dev->spi = spi;
  dev->cs_port = cs_port;
  dev->cs_pin = cs_pin;
  dev->reset_port = reset_port;
  dev->reset_pin = reset_pin;

  HAL_GPIO_WritePin(dev->cs_port, dev->cs_pin, GPIO_PIN_SET);
  HAL_GPIO_WritePin(dev->reset_port, dev->reset_pin, GPIO_PIN_SET);
  HAL_Delay(10U);
  HAL_GPIO_WritePin(dev->reset_port, dev->reset_pin, GPIO_PIN_RESET);
  HAL_Delay(10U);
  HAL_GPIO_WritePin(dev->reset_port, dev->reset_pin, GPIO_PIN_SET);
  HAL_Delay(20U);

  if (read_reg(dev, SX127X_REG_VERSION) != SX127X_VERSION_VALUE)
  {
    return -1;
  }

  radio_settings_t settings;
  radio_default_settings(&settings);
  settings.frequency_hz = frequency_hz;
  settings.power_dbm = (power_dbm > 17U) ? 17U : power_dbm;
  if (write_settings_registers(dev, &settings) != 0)
  {
    return -1;
  }
  store_settings(dev, &settings);
  return 0;
}

int radio_set_settings(radio_t *dev, const radio_settings_t *settings)
{
  if ((dev == NULL) || (dev->spi == NULL) || (dev->cs_port == NULL) ||
      (radio_settings_supported(settings) != 0))
  {
    return -1;
  }
  if (write_settings_registers(dev, settings) != 0)
  {
    return -1;
  }
  store_settings(dev, settings);
  return 0;
}

int radio_get_settings(const radio_t *dev, radio_settings_t *settings)
{
  if ((dev == NULL) || (settings == NULL))
  {
    return -1;
  }
  settings->frequency_hz = dev->frequency_hz;
  settings->power_dbm = dev->power_dbm;
  settings->bandwidth_khz = dev->bandwidth_khz;
  settings->spreading_factor = dev->spreading_factor;
  settings->coding_rate_num = dev->coding_rate_num;
  settings->coding_rate_den = dev->coding_rate_den;
  settings->sync_word = dev->sync_word;
  settings->crc_on = dev->crc_on;
  return 0;
}

int radio_start_receive(radio_t *dev)
{
  if ((dev == NULL) || (dev->spi == NULL) || (dev->cs_port == NULL))
  {
    return -1;
  }
  if ((write_reg(dev, SX127X_REG_IRQ_FLAGS, 0xFFU) != 0) ||
      (write_reg(dev, SX127X_REG_OP_MODE,
                 SX127X_LORA_BIT | SX127X_MODE_RX_CONTINUOUS) != 0))
  {
    return -1;
  }
  return 0;
}

int radio_receive(radio_t *dev,
                  uint8_t *data,
                  uint16_t max_len,
                  uint16_t *len)
{
  if ((dev == NULL) || (dev->spi == NULL) || (dev->cs_port == NULL) ||
      (data == NULL) || (len == NULL) || (max_len == 0U) ||
      (max_len > RADIO_MAX_PAYLOAD))
  {
    return -1;
  }

  *len = 0U;
  uint8_t flags = read_reg(dev, SX127X_REG_IRQ_FLAGS);
  if ((flags & SX127X_IRQ_CRC_ERR) != 0U)
  {
    (void)write_reg(dev, SX127X_REG_IRQ_FLAGS, 0xFFU);
    return -1;
  }
  if ((flags & SX127X_IRQ_RX_DONE) == 0U)
  {
    return 0;
  }

  uint8_t received_len = read_reg(dev, SX127X_REG_RX_NB_BYTES);
  uint8_t start_addr = read_reg(dev, SX127X_REG_FIFO_RX_CURRENT_ADDR);
  if ((received_len == 0U) || (received_len > max_len))
  {
    (void)write_reg(dev, SX127X_REG_IRQ_FLAGS, 0xFFU);
    return -1;
  }
  if ((write_reg(dev, SX127X_REG_FIFO_ADDR_PTR, start_addr) != 0) ||
      (read_burst(dev, SX127X_REG_FIFO, data, received_len) != 0))
  {
    (void)write_reg(dev, SX127X_REG_IRQ_FLAGS, 0xFFU);
    return -1;
  }
  (void)write_reg(dev, SX127X_REG_IRQ_FLAGS, 0xFFU);
  *len = (uint16_t)received_len;
  return 1;
}

int radio_send(radio_t *dev, const uint8_t *data, uint16_t len)
{
  if ((dev == NULL) || (data == NULL) || (len == 0U) ||
      (len > RADIO_MAX_PAYLOAD))
  {
    return -1;
  }

  if (write_reg(dev, SX127X_REG_OP_MODE,
                SX127X_LORA_BIT | SX127X_MODE_STANDBY) != 0)
  {
    return -1;
  }

  if ((write_reg(dev, SX127X_REG_FIFO_ADDR_PTR, 0x00U) != 0) ||
      (write_reg(dev, SX127X_REG_FIFO_TX_BASE_ADDR, 0x00U) != 0) ||
      (write_reg(dev, SX127X_REG_PAYLOAD_LENGTH, (uint8_t)len) != 0))
  {
    return -1;
  }
  if (write_burst(dev, SX127X_REG_FIFO, data, len) != 0)
  {
    return -1;
  }

  if ((write_reg(dev, SX127X_REG_IRQ_FLAGS, 0xFFU) != 0) ||
      (write_reg(dev, SX127X_REG_OP_MODE,
                 SX127X_LORA_BIT | SX127X_MODE_TX) != 0))
  {
    return -1;
  }

  uint32_t start = HAL_GetTick();
  uint8_t flags = 0U;
  do
  {
    flags = read_reg(dev, SX127X_REG_IRQ_FLAGS);
    if ((flags & SX127X_IRQ_TX_DONE) != 0U)
    {
      break;
    }
  } while ((HAL_GetTick() - start) < RADIO_TX_TIMEOUT_MS);

  (void)write_reg(dev, SX127X_REG_IRQ_FLAGS, 0xFFU);
  (void)write_reg(dev, SX127X_REG_OP_MODE,
                  SX127X_LORA_BIT | SX127X_MODE_STANDBY);

  return ((flags & SX127X_IRQ_TX_DONE) != 0U) ? 0 : -1;
}

int radio_check_config(radio_t *dev)
{
  if ((dev == NULL) || (dev->spi == NULL) || (dev->cs_port == NULL))
  {
    return -1;
  }

  radio_settings_t settings;
  radio_get_settings(dev, &settings);
  if (radio_settings_supported(&settings) != 0)
  {
    return -1;
  }

  uint32_t frf = frequency_register(settings.frequency_hz);
  if (read_reg(dev, SX127X_REG_VERSION) != SX127X_VERSION_VALUE)
  {
    return -1;
  }
  if ((read_reg(dev, SX127X_REG_FRF_MSB) != (uint8_t)(frf >> 16)) ||
      (read_reg(dev, SX127X_REG_FRF_MID) != (uint8_t)(frf >> 8)) ||
      (read_reg(dev, SX127X_REG_FRF_LSB) != (uint8_t)frf))
  {
    return -1;
  }
  if ((read_reg(dev, SX127X_REG_MODEM_CONFIG_1) != modem_config_1(&settings)) ||
      (read_reg(dev, SX127X_REG_MODEM_CONFIG_2) != modem_config_2(&settings)) ||
      (read_reg(dev, SX127X_REG_MODEM_CONFIG_3) != SX127X_MODEM_CONFIG_3_VALUE))
  {
    return -1;
  }
  if ((read_reg(dev, SX127X_REG_SYNC_WORD) != settings.sync_word) ||
      (read_reg(dev, SX127X_REG_PREAMBLE_MSB) != 0x00U) ||
      (read_reg(dev, SX127X_REG_PREAMBLE_LSB) != SX127X_PREAMBLE_LENGTH) ||
      (read_reg(dev, SX127X_REG_PA_CONFIG) != pa_config(settings.power_dbm)) ||
      (read_reg(dev, SX127X_REG_OP_MODE) !=
       (uint8_t)(SX127X_LORA_BIT | SX127X_MODE_STANDBY)))
  {
    return -1;
  }
  return 0;
}
