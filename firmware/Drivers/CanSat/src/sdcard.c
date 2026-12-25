#include "sdcard.h"

#include <stddef.h>

#define SD_TIMEOUT_MS 100U
#define SD_BLOCK_SIZE 512U

static int spi_xfer(sdcard_t *dev, const uint8_t *tx, uint8_t *rx, uint16_t len)
{
  return (HAL_SPI_TransmitReceive(dev->spi, (uint8_t *)tx, rx, len, SD_TIMEOUT_MS) == HAL_OK) ? 0 : -1;
}

static void cs_low(sdcard_t *dev)
{
  HAL_GPIO_WritePin(dev->cs_port, dev->cs_pin, GPIO_PIN_RESET);
}

static void cs_high(sdcard_t *dev)
{
  uint8_t dummy = 0xFFU;

  HAL_GPIO_WritePin(dev->cs_port, dev->cs_pin, GPIO_PIN_SET);
  (void)HAL_SPI_Transmit(dev->spi, &dummy, 1U, SD_TIMEOUT_MS);
}

static uint8_t send_command(sdcard_t *dev, uint8_t cmd, uint32_t arg, uint8_t crc)
{
  uint8_t tx[6] = {
      0x40U | cmd,
      (uint8_t)(arg >> 24),
      (uint8_t)(arg >> 16),
      (uint8_t)(arg >> 8),
      (uint8_t)arg,
      crc};
  uint8_t rx[6] = {0};
  uint8_t response = 0xFFU;
  uint8_t dummy = 0xFFU;

  cs_low(dev);
  if (spi_xfer(dev, tx, rx, 6U) != 0)
  {
    cs_high(dev);
    return 0xFFU;
  }

  for (uint8_t i = 0U; i < 16U; i++)
  {
    if (spi_xfer(dev, &dummy, &response, 1U) != 0)
    {
      cs_high(dev);
      return 0xFFU;
    }
    if ((response & 0x80U) == 0U)
    {
      break;
    }
  }

  if (((cmd == 8U) || (cmd == 41U)) && ((response & 0x80U) == 0U))
  {
    uint8_t trailing[4] = {0};
    (void)spi_xfer(dev, &dummy, trailing, 4U);
  }

  cs_high(dev);
  return response;
}

static int wait_ready(sdcard_t *dev, uint32_t timeout_ms)
{
  uint32_t start = HAL_GetTick();
  uint8_t dummy = 0xFFU;
  uint8_t response = 0U;

  do
  {
    if (spi_xfer(dev, &dummy, &response, 1U) != 0)
    {
      return -1;
    }
    if (response == 0xFFU)
    {
      return 0;
    }
  } while ((HAL_GetTick() - start) < timeout_ms);

  return -1;
}

int sdcard_init(sdcard_t *dev, SPI_HandleTypeDef *spi, GPIO_TypeDef *cs_port, uint16_t cs_pin)
{
  uint8_t dummy[10];
  uint8_t response = 0U;

  if ((dev == NULL) || (spi == NULL) || (cs_port == NULL) || (cs_pin == 0U))
  {
    return -1;
  }

  dev->spi = spi;
  dev->cs_port = cs_port;
  dev->cs_pin = cs_pin;

  for (uint8_t i = 0U; i < 10U; i++)
  {
    dummy[i] = 0xFFU;
  }
  HAL_GPIO_WritePin(dev->cs_port, dev->cs_pin, GPIO_PIN_SET);
  (void)HAL_SPI_Transmit(dev->spi, dummy, sizeof(dummy), SD_TIMEOUT_MS);
  HAL_Delay(1U);

  if (send_command(dev, 0U, 0U, 0x95U) != 0x01U)
  {
    return -1;
  }

  response = send_command(dev, 8U, 0x000001AAU, 0x87U);
  if (response != 0x01U)
  {
    return -1;
  }

  for (uint16_t retry = 0U; retry < 1000U; retry++)
  {
    (void)send_command(dev, 55U, 0U, 0x01U);
    response = send_command(dev, 41U, 0x40000000U, 0x01U);
    if (response == 0x00U)
    {
      break;
    }
    HAL_Delay(1U);
  }
  if (response != 0x00U)
  {
    return -1;
  }

  if (send_command(dev, 16U, SD_BLOCK_SIZE, 0x01U) != 0x00U)
  {
    return -1;
  }

  return 0;
}

int sdcard_write_block(sdcard_t *dev, uint32_t lba, const uint8_t *data)
{
  uint8_t start_token = 0xFEU;
  uint8_t crc[2] = {0xFFU, 0xFFU};
  uint8_t response = 0xFFU;

  if ((dev == NULL) || (data == NULL))
  {
    return -1;
  }

  if (send_command(dev, 24U, lba, 0x01U) != 0x00U)
  {
    return -1;
  }

  cs_low(dev);
  if ((spi_xfer(dev, &start_token, &response, 1U) != 0) ||
      (HAL_SPI_Transmit(dev->spi, (uint8_t *)data, SD_BLOCK_SIZE, SD_TIMEOUT_MS) != HAL_OK) ||
      (spi_xfer(dev, crc, &response, 2U) != 0))
  {
    cs_high(dev);
    return -1;
  }

  response = 0xFFU;
  for (uint8_t i = 0U; i < 16U; i++)
  {
    if (spi_xfer(dev, crc, &response, 1U) != 0)
    {
      cs_high(dev);
      return -1;
    }
    if ((response & 0x1FU) != 0x1FU)
    {
      break;
    }
  }
  if ((response & 0x1FU) != 0x05U)
  {
    cs_high(dev);
    return -1;
  }

  if (wait_ready(dev, SD_TIMEOUT_MS) != 0)
  {
    cs_high(dev);
    return -1;
  }

  cs_high(dev);
  return 0;
}

int sdcard_read_block(sdcard_t *dev, uint32_t lba, uint8_t *data)
{
  uint8_t dummy = 0xFFU;
  uint8_t response = 0xFFU;
  uint8_t crc_tx[2] = {0xFFU, 0xFFU};
  uint8_t crc_rx[2] = {0U, 0U};

  if ((dev == NULL) || (data == NULL))
  {
    return -1;
  }

  if (send_command(dev, 17U, lba, 0x01U) != 0x00U)
  {
    return -1;
  }

  cs_low(dev);
  uint32_t start = HAL_GetTick();
  do
  {
    if (spi_xfer(dev, &dummy, &response, 1U) != 0)
    {
      cs_high(dev);
      return -1;
    }
    if (response == 0xFEU)
    {
      break;
    }
  } while ((HAL_GetTick() - start) < SD_TIMEOUT_MS);

  if (response != 0xFEU)
  {
    cs_high(dev);
    return -1;
  }

  if (HAL_SPI_Receive(dev->spi, data, SD_BLOCK_SIZE, SD_TIMEOUT_MS) != HAL_OK)
  {
    cs_high(dev);
    return -1;
  }
  if (spi_xfer(dev, crc_tx, crc_rx, 2U) != 0)
  {
    cs_high(dev);
    return -1;
  }

  cs_high(dev);
  return 0;
}
