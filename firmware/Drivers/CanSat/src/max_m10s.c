#include "max_m10s.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static max_m10s_t *active_gps = NULL;

static int hex_value(char c)
{
  if ((c >= '0') && (c <= '9'))
  {
    return c - '0';
  }
  if ((c >= 'A') && (c <= 'F'))
  {
    return c - 'A' + 10;
  }
  if ((c >= 'a') && (c <= 'f'))
  {
    return c - 'a' + 10;
  }
  return -1;
}

static int checksum_ok(const char *sentence)
{
  uint8_t checksum = 0U;
  const char *p = sentence + 1;

  while ((*p != '\0') && (*p != '*'))
  {
    checksum ^= (uint8_t)*p++;
  }
  if (*p != '*')
  {
    return 0;
  }

  int high = hex_value(p[1]);
  int low = hex_value(p[2]);
  if ((high < 0) || (low < 0))
  {
    return 0;
  }

  return checksum == (uint8_t)((high << 4) | low);
}

static int split_fields(char *sentence, char *fields[], int max_fields)
{
  int count = 0;
  char *star = strchr(sentence, '*');

  if (star != NULL)
  {
    *star = '\0';
  }

  fields[count++] = sentence;
  for (char *p = sentence; (*p != '\0') && (count < max_fields); p++)
  {
    if (*p == ',')
    {
      *p = '\0';
      fields[count++] = p + 1;
    }
  }

  return count;
}

static double nmea_coordinate(const char *value, const char *hemisphere)
{
  if ((value == NULL) || (value[0] == '\0'))
  {
    return 0.0;
  }

  double raw = strtod(value, NULL);
  int degrees = (int)(raw / 100.0);
  double coordinate = (double)degrees + (raw - (double)degrees * 100.0) / 60.0;

  if ((hemisphere[0] == 'S') || (hemisphere[0] == 'W'))
  {
    coordinate = -coordinate;
  }

  return coordinate;
}

static void parse_sentence(max_m10s_t *dev, char *sentence)
{
  char *fields[20];
  int count = 0;

  if ((sentence[0] != '$') || !checksum_ok(sentence))
  {
    return;
  }

  count = split_fields(sentence, fields, 20);
  if ((count == 0) || (strlen(fields[0]) < 6U))
  {
    return;
  }

  const char *type = fields[0] + 3;

  if ((strcmp(type, "RMC") == 0) && (count >= 7))
  {
    dev->fix = (fields[2][0] == 'A') ? 1U : 0U;
    if (dev->fix != 0U)
    {
      dev->lat_deg = nmea_coordinate(fields[3], fields[4]);
      dev->lon_deg = nmea_coordinate(fields[5], fields[6]);
    }
    dev->updated = 1U;
    dev->last_update_ms = HAL_GetTick();
  }
  else if ((strcmp(type, "GGA") == 0) && (count >= 10))
  {
    dev->fix = (fields[6][0] != '0') ? 1U : 0U;
    dev->sats = (uint8_t)atoi(fields[7]);
    if (fields[9][0] != '\0')
    {
      dev->alt_m = (float)atof(fields[9]);
    }
    dev->updated = 1U;
    dev->last_update_ms = HAL_GetTick();
  }
}

int max_m10s_init(max_m10s_t *dev, UART_HandleTypeDef *uart, GPIO_TypeDef *reset_port, uint16_t reset_pin)
{
  if ((dev == NULL) || (uart == NULL) || (reset_port == NULL) || (reset_pin == 0U))
  {
    return -1;
  }

  memset(dev, 0, sizeof(*dev));
  dev->uart = uart;
  dev->reset_port = reset_port;
  dev->reset_pin = reset_pin;
  dev->baud = MAX_M10S_UART_BAUD;
  active_gps = dev;

  __HAL_UART_CLEAR_FLAG(dev->uart, UART_CLEAR_OREF | UART_CLEAR_FEF | UART_CLEAR_NEF);
  HAL_NVIC_SetPriority(USART1_IRQn, 5U, 0U);
  HAL_NVIC_EnableIRQ(USART1_IRQn);
  __HAL_UART_ENABLE_IT(dev->uart, UART_IT_RXNE);

  return 0;
}

int max_m10s_is_fresh(const max_m10s_t *dev, uint32_t now_ms, uint32_t timeout_ms)
{
  if ((dev == NULL) || (dev->fix == 0U))
  {
    return 0;
  }

  return ((uint32_t)(now_ms - dev->last_update_ms) <= timeout_ms) ? 1 : 0;
}

int max_m10s_poll(max_m10s_t *dev)
{
  if (dev == NULL)
  {
    return -1;
  }

  while (dev->rx_tail != dev->rx_head)
  {
    char c = (char)dev->rx_buffer[dev->rx_tail];
    dev->rx_tail = (uint16_t)((dev->rx_tail + 1U) % MAX_M10S_RX_BUFFER_SIZE);

    if (c == '$')
    {
      dev->line_len = 0U;
    }

    if (c == '\n')
    {
      dev->line[dev->line_len] = '\0';
      parse_sentence(dev, dev->line);
      dev->line_len = 0U;
    }
    else if (c != '\r')
    {
      if (dev->line_len < (MAX_M10S_LINE_SIZE - 1U))
      {
        dev->line[dev->line_len++] = c;
      }
      else
      {
        dev->line_len = 0U;
      }
    }
  }

  if (max_m10s_is_fresh(dev, HAL_GetTick(), MAX_M10S_FIX_TIMEOUT_MS) == 0)
  {
    dev->fix = 0U;
    dev->sats = 0U;
  }

  if (dev->updated != 0U)
  {
    dev->updated = 0U;
    return 1;
  }

  return 0;
}

void max_m10s_irq_handler(void)
{
  uint32_t isr = USART1->ISR;

  if ((isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE)) != 0U)
  {
    USART1->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF;
  }

  if ((isr & USART_ISR_RXNE_RXFNE) != 0U)
  {
    uint8_t byte = (uint8_t)USART1->RDR;

    if (active_gps != NULL)
    {
      uint16_t next = (uint16_t)((active_gps->rx_head + 1U) % MAX_M10S_RX_BUFFER_SIZE);
      if (next != active_gps->rx_tail)
      {
        active_gps->rx_buffer[active_gps->rx_head] = byte;
        active_gps->rx_head = next;
      }
    }
  }
}
