#include "radio.h"

#include <stddef.h>

#define SX127X_REG_FIFO               0x00U
#define SX127X_REG_OP_MODE            0x01U
#define SX127X_REG_FRF_MSB            0x06U
#define SX127X_REG_FRF_MID            0x07U
#define SX127X_REG_FRF_LSB            0x08U
#define SX127X_REG_PA_CONFIG          0x09U
#define SX127X_REG_FIFO_ADDR_PTR      0x0DU
#define SX127X_REG_FIFO_TX_BASE_ADDR  0x0EU
#define SX127X_REG_IRQ_FLAGS          0x12U
#define SX127X_REG_PAYLOAD_LENGTH     0x22U
#define SX127X_REG_MODEM_CONFIG_1     0x1DU
#define SX127X_REG_MODEM_CONFIG_2     0x1EU
#define SX127X_REG_PREAMBLE_MSB       0x20U
#define SX127X_REG_PREAMBLE_LSB       0x21U
#define SX127X_REG_MODEM_CONFIG_3     0x26U
#define SX127X_REG_SYNC_WORD          0x39U
#define SX127X_REG_VERSION            0x42U

#define SX127X_MODE_SLEEP             0x00U
#define SX127X_MODE_STANDBY           0x01U
#define SX127X_MODE_TX                0x03U
#define SX127X_LORA_BIT               0x80U
#define SX127X_IRQ_TX_DONE            0x08U
#define SX127X_VERSION_VALUE          0x12U

#define RADIO_SPI_TIMEOUT_MS          50U
#define RADIO_TX_TIMEOUT_MS           2000U
#define RADIO_MAX_PAYLOAD             255U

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

  dev->spi = spi;
  dev->cs_port = cs_port;
  dev->cs_pin = cs_pin;
  dev->reset_port = reset_port;
  dev->reset_pin = reset_pin;
  dev->frequency_hz = frequency_hz;
  dev->power_dbm = (power_dbm > 17U) ? 17U : power_dbm;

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

  if (write_reg(dev, SX127X_REG_OP_MODE, SX127X_LORA_BIT | SX127X_MODE_SLEEP) != 0)
  {
    return -1;
  }

  uint32_t frf = (uint32_t)(((uint64_t)dev->frequency_hz * 524288ULL) / 32000000ULL);
  if ((write_reg(dev, SX127X_REG_FRF_MSB, (uint8_t)(frf >> 16)) != 0) ||
      (write_reg(dev, SX127X_REG_FRF_MID, (uint8_t)(frf >> 8)) != 0) ||
      (write_reg(dev, SX127X_REG_FRF_LSB, (uint8_t)frf) != 0))
  {
    return -1;
  }

  if ((write_reg(dev, SX127X_REG_FIFO_TX_BASE_ADDR, 0x00U) != 0) ||
      (write_reg(dev, SX127X_REG_FIFO_ADDR_PTR, 0x00U) != 0) ||
      (write_reg(dev, SX127X_REG_SYNC_WORD, RADIO_SYNC_WORD_VALUE) != 0) ||
      (write_reg(dev, SX127X_REG_MODEM_CONFIG_1,
                 RADIO_MODEM_CONFIG_1_VALUE) != 0) ||
      (write_reg(dev, SX127X_REG_MODEM_CONFIG_2,
                 RADIO_MODEM_CONFIG_2_VALUE) != 0) ||
      (write_reg(dev, SX127X_REG_MODEM_CONFIG_3,
                 RADIO_MODEM_CONFIG_3_VALUE) != 0) ||
      (write_reg(dev, SX127X_REG_PREAMBLE_MSB, 0x00U) != 0) ||
      (write_reg(dev, SX127X_REG_PREAMBLE_LSB, 0x08U) != 0))
  {
    return -1;
  }

  uint8_t output_power = (dev->power_dbm > 2U) ? (uint8_t)(dev->power_dbm - 2U) : 0U;
  if (write_reg(dev, SX127X_REG_PA_CONFIG,
                (uint8_t)(0x80U | 0x70U | (output_power & 0x0FU))) != 0)
  {
    return -1;
  }

  if (write_reg(dev, SX127X_REG_OP_MODE,
                SX127X_LORA_BIT | SX127X_MODE_STANDBY) != 0)
  {
    return -1;
  }

  return 0;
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
  if ((dev == NULL) || (dev->spi == NULL) || (dev->cs_port == NULL) ||
      (dev->frequency_hz == 0U))
  {
    return -1;
  }

  uint32_t frf = (uint32_t)(((uint64_t)dev->frequency_hz * 524288ULL) / 32000000ULL);
  uint8_t output_power = (dev->power_dbm > 2U) ? (uint8_t)(dev->power_dbm - 2U) : 0U;
  uint8_t expected_pa = (uint8_t)(0x80U | 0x70U | (output_power & 0x0FU));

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
  if ((read_reg(dev, SX127X_REG_MODEM_CONFIG_1) != RADIO_MODEM_CONFIG_1_VALUE) ||
      (read_reg(dev, SX127X_REG_MODEM_CONFIG_2) != RADIO_MODEM_CONFIG_2_VALUE) ||
      (read_reg(dev, SX127X_REG_MODEM_CONFIG_3) != RADIO_MODEM_CONFIG_3_VALUE))
  {
    return -1;
  }
  if ((read_reg(dev, SX127X_REG_SYNC_WORD) != RADIO_SYNC_WORD_VALUE) ||
      (read_reg(dev, SX127X_REG_PREAMBLE_MSB) != 0x00U) ||
      (read_reg(dev, SX127X_REG_PREAMBLE_LSB) != 0x08U) ||
      (read_reg(dev, SX127X_REG_PA_CONFIG) != expected_pa) ||
      (read_reg(dev, SX127X_REG_OP_MODE) !=
       (uint8_t)(SX127X_LORA_BIT | SX127X_MODE_STANDBY)))
  {
    return -1;
  }

  return 0;
}
