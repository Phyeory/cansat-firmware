#pragma once

#include <stdint.h>
#include <stddef.h>

typedef enum
{
  HAL_OK = 0x00U,
  HAL_ERROR = 0x01U,
  HAL_BUSY = 0x02U,
  HAL_TIMEOUT = 0x03U
} HAL_StatusTypeDef;

typedef enum
{
  GPIO_PIN_RESET = 0U,
  GPIO_PIN_SET = 1U
} GPIO_PinState;

typedef struct
{
  uint32_t dummy;
} GPIO_TypeDef;

typedef struct
{
  uint32_t dummy;
} SPI_HandleTypeDef;

typedef struct
{
  uint32_t dummy;
} I2C_HandleTypeDef;

typedef struct
{
  uint32_t dummy;
} UART_HandleTypeDef;

typedef struct
{
  uint32_t compare[8];
} TIM_HandleTypeDef;

typedef struct
{
  uint32_t Setup[12];
} PCD_HandleTypeDef;

#define EP_TYPE_CTRL 0U
#define EP_TYPE_BULK 2U
#define EP_TYPE_INTR 3U
#define PCD_SNG_BUF  0U

typedef struct
{
  uint32_t ISR;
  uint32_t ICR;
  uint32_t RDR;
} USART_TypeDef;

extern USART_TypeDef fake_usart1;
#define USART1 (&fake_usart1)

#define TIM_CHANNEL_1 0U
#define TIM_CHANNEL_2 1U
#define TIM_CHANNEL_3 2U
#define TIM_CHANNEL_4 3U

#define UART_CLEAR_OREF 0x01U
#define UART_CLEAR_FEF  0x02U
#define UART_CLEAR_NEF  0x04U
#define UART_IT_RXNE    0x20U
#define USART_ISR_ORE   0x08U
#define USART_ISR_FE    0x02U
#define USART_ISR_NE    0x04U
#define USART_ISR_RXNE_RXFNE 0x20U
#define USART_ICR_ORECF 0x08U
#define USART_ICR_FECF  0x02U
#define USART_ICR_NECF  0x04U
#define USART1_IRQn     37

void HAL_Init(void);
uint32_t HAL_GetTick(void);
void HAL_Delay(uint32_t delay_ms);
void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState state);
HAL_StatusTypeDef HAL_SPI_TransmitReceive(SPI_HandleTypeDef *hspi,
                                           uint8_t *tx,
                                           uint8_t *rx,
                                           uint16_t len,
                                           uint32_t timeout);
HAL_StatusTypeDef HAL_SPI_Transmit(SPI_HandleTypeDef *hspi,
                                    uint8_t *tx,
                                    uint16_t len,
                                    uint32_t timeout);
HAL_StatusTypeDef HAL_SPI_Receive(SPI_HandleTypeDef *hspi,
                                   uint8_t *rx,
                                   uint16_t len,
                                   uint32_t timeout);
HAL_StatusTypeDef HAL_I2C_Master_Transmit(I2C_HandleTypeDef *hi2c,
                                           uint16_t address,
                                           uint8_t *data,
                                           uint16_t len,
                                           uint32_t timeout);
HAL_StatusTypeDef HAL_I2C_Master_Receive(I2C_HandleTypeDef *hi2c,
                                          uint16_t address,
                                          uint8_t *data,
                                          uint16_t len,
                                          uint32_t timeout);
HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef *htim, uint32_t channel);
HAL_StatusTypeDef HAL_TIM_PWM_Stop(TIM_HandleTypeDef *htim, uint32_t channel);
void HAL_NVIC_SetPriority(int irqn, uint32_t priority, uint32_t subpriority);
void HAL_NVIC_EnableIRQ(int irqn);
HAL_StatusTypeDef HAL_PCD_Start(PCD_HandleTypeDef *hpcd);
HAL_StatusTypeDef HAL_PCDEx_PMAConfig(PCD_HandleTypeDef *hpcd,
                                       uint16_t ep_addr,
                                       uint16_t ep_kind,
                                       uint32_t pmaadress);
HAL_StatusTypeDef HAL_PCD_EP_Open(PCD_HandleTypeDef *hpcd,
                                   uint8_t ep_addr,
                                   uint16_t ep_mps,
                                   uint8_t ep_type);
HAL_StatusTypeDef HAL_PCD_EP_Receive(PCD_HandleTypeDef *hpcd,
                                      uint8_t ep_addr,
                                      uint8_t *pBuf,
                                      uint32_t len);
HAL_StatusTypeDef HAL_PCD_EP_Transmit(PCD_HandleTypeDef *hpcd,
                                       uint8_t ep_addr,
                                       uint8_t *pBuf,
                                       uint32_t len);
HAL_StatusTypeDef HAL_PCD_EP_SetStall(PCD_HandleTypeDef *hpcd, uint8_t ep_addr);
HAL_StatusTypeDef HAL_PCD_EP_ClrStall(PCD_HandleTypeDef *hpcd, uint8_t ep_addr);
HAL_StatusTypeDef HAL_PCD_SetAddress(PCD_HandleTypeDef *hpcd, uint8_t address);
uint32_t HAL_PCD_EP_GetRxCount(PCD_HandleTypeDef const *hpcd, uint8_t ep_addr);
void HAL_PCD_SetupStageCallback(PCD_HandleTypeDef *hpcd);
void HAL_PCD_ResetCallback(PCD_HandleTypeDef *hpcd);
void HAL_PCD_DataInStageCallback(PCD_HandleTypeDef *hpcd, uint8_t epnum);
void HAL_PCD_DataOutStageCallback(PCD_HandleTypeDef *hpcd, uint8_t epnum);

#define __HAL_TIM_SET_COMPARE(htim, channel, value) \
  do { (htim)->compare[(channel)] = (uint32_t)(value); } while (0)
#define __HAL_TIM_GET_COMPARE(htim, channel) ((htim)->compare[(channel)])
#define __HAL_UART_CLEAR_FLAG(huart, flag) \
  do { (void)(huart); (void)(flag); } while (0)
#define __HAL_UART_ENABLE_IT(huart, it) \
  do { (void)(huart); (void)(it); } while (0)
