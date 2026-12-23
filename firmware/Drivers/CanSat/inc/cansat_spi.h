#pragma once

#include "stm32g4xx_hal.h"

int cansat_spi_transfer(SPI_HandleTypeDef *spi,
                        GPIO_TypeDef *cs_port,
                        uint16_t cs_pin,
                        const uint8_t *tx,
                        uint8_t *rx,
                        uint16_t len);
