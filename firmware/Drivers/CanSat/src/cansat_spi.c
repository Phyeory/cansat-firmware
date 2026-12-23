#include "cansat_spi.h"

#include <stddef.h>

#define CANSAT_SPI_TIMEOUT_MS 50U

int cansat_spi_transfer(SPI_HandleTypeDef *spi,
                        GPIO_TypeDef *cs_port,
                        uint16_t cs_pin,
                        const uint8_t *tx,
                        uint8_t *rx,
                        uint16_t len)
{
  if ((spi == NULL) || (cs_port == NULL) || (cs_pin == 0U) || (len == 0U) ||
      ((tx == NULL) && (rx == NULL)))
  {
    return -1;
  }

  HAL_GPIO_WritePin(cs_port, cs_pin, GPIO_PIN_RESET);
  HAL_StatusTypeDef status = HAL_SPI_TransmitReceive(
      spi, (uint8_t *)tx, rx, len, CANSAT_SPI_TIMEOUT_MS);
  HAL_GPIO_WritePin(cs_port, cs_pin, GPIO_PIN_SET);

  return (status == HAL_OK) ? 0 : -1;
}
