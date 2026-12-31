#include "test_support.h"

#include <stdio.h>
#include <string.h>

USART_TypeDef fake_usart1;

fake_hal_state_t fake_hal;

void fake_hal_reset(void)
{
  memset(&fake_hal, 0, sizeof(fake_hal));
  fake_hal.regs[0x42] = 0x12U;
  memset(&fake_usart1, 0, sizeof(fake_usart1));
}

void fake_hal_set_rx_packet(const uint8_t *data, uint16_t len)
{
  if ((data == NULL) || (len == 0U) || (len > sizeof(fake_hal.rx_packet)))
  {
    return;
  }
  memcpy(fake_hal.rx_packet, data, len);
  fake_hal.rx_packet_len = (uint8_t)len;
  fake_hal.rx_packet_ready = 1U;
  fake_hal.irq_flags |= 0x40U;
}

uint32_t HAL_GetTick(void)
{
  if (fake_hal.tick_auto_increment != 0U)
  {
    fake_hal.tick++;
  }
  return fake_hal.tick;
}

void HAL_Delay(uint32_t delay_ms)
{
  fake_hal.delay_calls++;
  fake_hal.tick += delay_ms;
}

void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState state)
{
  (void)port;
  (void)pin;
  (void)state;
  fake_hal.gpio_writes++;
}

HAL_StatusTypeDef HAL_SPI_TransmitReceive(SPI_HandleTypeDef *hspi,
                                           uint8_t *tx,
                                           uint8_t *rx,
                                           uint16_t len,
                                           uint32_t timeout)
{
  (void)hspi;
  (void)timeout;
  fake_hal.spi_calls++;
  if (fake_hal.spi_fail != 0U)
  {
    return HAL_ERROR;
  }
  if ((tx == NULL) || (rx == NULL))
  {
    return HAL_ERROR;
  }

  if (len == 2U)
  {
    uint8_t address = tx[0];
    uint8_t reg = (uint8_t)(address & 0x7FU);
    if ((address & 0x80U) != 0U)
    {
      if (reg == 0x12U)
      {
        fake_hal.irq_flags = 0U;
        fake_hal.rx_packet_ready = 0U;
      }
      else
      {
        fake_hal.regs[reg] = tx[1];
        if ((reg == 0x01U) && ((tx[1] & 0x03U) == 0x03U) &&
            (fake_hal.suppress_tx_done == 0U))
        {
          fake_hal.irq_flags = 0x08U;
        }
      }
      rx[0] = 0U;
      rx[1] = 0U;
    }
    else
    {
      rx[0] = 0U;
      if ((reg == 0x13U) && (fake_hal.rx_packet_ready != 0U))
      {
        rx[1] = fake_hal.rx_packet_len;
      }
      else if ((reg == 0x10U) && (fake_hal.rx_packet_ready != 0U))
      {
        rx[1] = 0U;
      }
      else if (reg == 0x12U)
      {
        rx[1] = fake_hal.irq_flags;
      }
      else
      {
        rx[1] = fake_hal.regs[reg];
      }
    }
  }
  else if ((len > 1U) && (tx[0] == 0x00U) &&
           (fake_hal.rx_packet_ready != 0U))
  {
    rx[0] = 0U;
    for (uint16_t i = 1U; i < len; i++)
    {
      uint16_t index = (uint16_t)(i - 1U);
      rx[i] = (index < fake_hal.rx_packet_len)
                  ? fake_hal.rx_packet[index] : 0U;
    }
  }
  else
  {
    for (uint16_t i = 0U; i < len; i++)
    {
      rx[i] = tx[i];
    }
  }
  return HAL_OK;
}

HAL_StatusTypeDef HAL_SPI_Transmit(SPI_HandleTypeDef *hspi,
                                    uint8_t *tx,
                                    uint16_t len,
                                    uint32_t timeout)
{
  (void)hspi;
  (void)timeout;
  fake_hal.spi_calls++;
  if (fake_hal.spi_fail != 0U)
  {
    return HAL_ERROR;
  }
  if ((tx == NULL) || (len == 0U))
  {
    return HAL_ERROR;
  }
  if (len <= sizeof(fake_hal.last_tx))
  {
    memcpy(fake_hal.last_tx, tx, len);
    fake_hal.last_tx_len = len;
  }
  return HAL_OK;
}

HAL_StatusTypeDef HAL_SPI_Receive(SPI_HandleTypeDef *hspi,
                                   uint8_t *rx,
                                   uint16_t len,
                                   uint32_t timeout)
{
  (void)hspi;
  (void)timeout;
  if ((fake_hal.spi_fail != 0U) || (fake_hal.spi_receive_fail != 0U) ||
      (rx == NULL))
  {
    return HAL_ERROR;
  }
  memset(rx, 0, len);
  return HAL_OK;
}

HAL_StatusTypeDef HAL_I2C_Master_Transmit(I2C_HandleTypeDef *hi2c,
                                           uint16_t address,
                                           uint8_t *data,
                                           uint16_t len,
                                           uint32_t timeout)
{
  (void)hi2c;
  (void)address;
  (void)data;
  (void)len;
  (void)timeout;
  return HAL_OK;
}

HAL_StatusTypeDef HAL_I2C_Master_Receive(I2C_HandleTypeDef *hi2c,
                                          uint16_t address,
                                          uint8_t *data,
                                          uint16_t len,
                                          uint32_t timeout)
{
  (void)hi2c;
  (void)address;
  (void)timeout;
  if (data != NULL)
  {
    memset(data, 0, len);
  }
  return HAL_OK;
}

HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef *htim, uint32_t channel)
{
  (void)htim;
  (void)channel;
  return (fake_hal.pwm_start_fail != 0U) ? HAL_ERROR : HAL_OK;
}

HAL_StatusTypeDef HAL_TIM_PWM_Stop(TIM_HandleTypeDef *htim, uint32_t channel)
{
  (void)htim;
  (void)channel;
  return (fake_hal.pwm_stop_fail != 0U) ? HAL_ERROR : HAL_OK;
}

void HAL_NVIC_SetPriority(int irqn, uint32_t priority, uint32_t subpriority)
{
  (void)irqn;
  (void)priority;
  (void)subpriority;
}

void HAL_NVIC_EnableIRQ(int irqn)
{
  (void)irqn;
}

void HAL_Init(void)
{
}

HAL_StatusTypeDef HAL_PCD_Start(PCD_HandleTypeDef *hpcd)
{
  (void)hpcd;
  fake_hal.pcd_start_calls++;
  return HAL_OK;
}

HAL_StatusTypeDef HAL_PCDEx_PMAConfig(PCD_HandleTypeDef *hpcd,
                                       uint16_t ep_addr,
                                       uint16_t ep_kind,
                                       uint32_t pmaadress)
{
  (void)hpcd;
  (void)ep_addr;
  (void)ep_kind;
  (void)pmaadress;
  fake_hal.pcd_pma_calls++;
  return HAL_OK;
}

HAL_StatusTypeDef HAL_PCD_EP_Open(PCD_HandleTypeDef *hpcd,
                                   uint8_t ep_addr,
                                   uint16_t ep_mps,
                                   uint8_t ep_type)
{
  (void)hpcd;
  (void)ep_addr;
  (void)ep_mps;
  (void)ep_type;
  fake_hal.pcd_open_calls++;
  return HAL_OK;
}

HAL_StatusTypeDef HAL_PCD_EP_Receive(PCD_HandleTypeDef *hpcd,
                                      uint8_t ep_addr,
                                      uint8_t *pBuf,
                                      uint32_t len)
{
  (void)hpcd;
  fake_hal.pcd_rx_calls++;
  fake_hal.pcd_last_rx_ep = ep_addr;
  fake_hal.pcd_last_rx_buffer = pBuf;
  fake_hal.pcd_last_rx_len = (uint16_t)len;
  return HAL_OK;
}

HAL_StatusTypeDef HAL_PCD_EP_Transmit(PCD_HandleTypeDef *hpcd,
                                       uint8_t ep_addr,
                                       uint8_t *pBuf,
                                       uint32_t len)
{
  (void)hpcd;
  fake_hal.pcd_tx_calls++;
  fake_hal.pcd_last_tx_ep = ep_addr;
  if ((pBuf != NULL) && (len <= sizeof(fake_hal.pcd_last_tx)))
  {
    memcpy(fake_hal.pcd_last_tx, pBuf, len);
  }
  fake_hal.pcd_last_tx_len = (uint16_t)len;
  return HAL_OK;
}

HAL_StatusTypeDef HAL_PCD_EP_SetStall(PCD_HandleTypeDef *hpcd, uint8_t ep_addr)
{
  (void)hpcd;
  (void)ep_addr;
  fake_hal.pcd_stall_calls++;
  return HAL_OK;
}

HAL_StatusTypeDef HAL_PCD_EP_ClrStall(PCD_HandleTypeDef *hpcd, uint8_t ep_addr)
{
  (void)hpcd;
  (void)ep_addr;
  return HAL_OK;
}

HAL_StatusTypeDef HAL_PCD_SetAddress(PCD_HandleTypeDef *hpcd, uint8_t address)
{
  (void)hpcd;
  fake_hal.pcd_address = address;
  return HAL_OK;
}

uint32_t HAL_PCD_EP_GetRxCount(PCD_HandleTypeDef const *hpcd, uint8_t ep_addr)
{
  (void)hpcd;
  (void)ep_addr;
  return fake_hal.pcd_rx_count;
}
