#pragma once

#include "cansat_actuator.h"
#include "cansat_csv_log.h"
#include "cansat_devices.h"
#include "cansat_event_log.h"
#include "cansat_event_queue.h"
#include "cansat_frame.h"
#include "cansat_ground_cal.h"
#include "cansat_link.h"
#include "cansat_tx_queue.h"
#include "cansat_state.h"

#include <stdint.h>

typedef struct
{
  cansat_devices_t devices;
  cansat_devices_status_t init_status;
  cansat_link_t link;
  cansat_telemetry_queue_t telemetry_queue;
  cansat_sd_log_t sd_log;
  cansat_csv_log_t csv_log;
  cansat_tx_queue_t tx_queue;
  cansat_actuator_t actuator;
  cansat_ground_reference_t ground_reference;
  cansat_state_machine_t state_machine;
  cansat_frame_t flight_frame;
  int init_result;
  uint32_t last_sample_ms;
  uint32_t last_telemetry_ms;
  uint32_t frame_seq;
  uint32_t tx_seq;
} cansat_app_t;

int cansat_app_init(cansat_app_t *app,
                    I2C_HandleTypeDef *i2c1,
                    SPI_HandleTypeDef *spi1,
                    SPI_HandleTypeDef *spi2,
                    SPI_HandleTypeDef *spi3,
                    UART_HandleTypeDef *usart1,
                    PCD_HandleTypeDef *usb_fs,
                    TIM_HandleTypeDef *tim2);
int cansat_app_arm(cansat_app_t *app);
int cansat_app_disarm(cansat_app_t *app);
void cansat_app_update(cansat_app_t *app);
