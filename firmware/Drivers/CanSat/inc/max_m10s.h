#pragma once

#include "stm32g4xx_hal.h"

#define MAX_M10S_UART_BAUD 9600U
#define MAX_M10S_RX_BUFFER_SIZE 512U
#define MAX_M10S_LINE_SIZE 100U
#define MAX_M10S_FIX_TIMEOUT_MS 2000U

typedef struct
{
  UART_HandleTypeDef *uart;
  GPIO_TypeDef *reset_port;
  uint16_t reset_pin;
  uint32_t baud;
  volatile uint8_t rx_buffer[MAX_M10S_RX_BUFFER_SIZE];
  volatile uint16_t rx_head;
  volatile uint16_t rx_tail;
  char line[MAX_M10S_LINE_SIZE];
  uint16_t line_len;
  double lat_deg;
  double lon_deg;
  float alt_m;
  uint8_t sats;
  uint8_t fix;
  uint8_t updated;
  uint32_t last_update_ms;
} max_m10s_t;

int max_m10s_init(max_m10s_t *dev, UART_HandleTypeDef *uart, GPIO_TypeDef *reset_port, uint16_t reset_pin);
/* Poll returns 1 when updates were consumed, 0 when none are available, -1 on error. */
int max_m10s_poll(max_m10s_t *dev);
/* Return 1 when the receiver has a fix whose last update is no older than timeout_ms. */
int max_m10s_is_fresh(const max_m10s_t *dev, uint32_t now_ms, uint32_t timeout_ms);
void max_m10s_irq_handler(void);
