#pragma once

#include "stm32g4xx_hal.h"
#include "cansat_devices.h"
#include "cansat_ground_cal.h"

#include <stdint.h>
#include <stdio.h>

#define FAKE_SD_SECTORS 8192U

typedef struct
{
  uint32_t tick;
  uint8_t tick_auto_increment;
  uint8_t spi_fail;
  uint8_t spi_receive_fail;
  uint8_t pwm_start_fail;
  uint8_t pwm_stop_fail;
  uint8_t regs[128];
  uint8_t irq_flags;
  uint8_t suppress_tx_done;
  uint8_t last_tx[512];
  uint16_t last_tx_len;
  uint32_t spi_calls;
  uint32_t gpio_writes;
  uint32_t delay_calls;
} fake_hal_state_t;

typedef struct
{
  int bmp_result;
  bmp581_data_t bmp;
  int bme_start_result;
  int bme_result;
  uint8_t bme_zero_reads;
  bme688_data_t bme;
  int lsm_result;
  lsm6dsv_data_t lsm;
  int mlx_result;
  uint8_t mlx_zero_reads;
  mlx90395_data_t mlx;
  int sht_start_result;
  int sht_result;
  sht45_data_t sht;
} fake_sensors_state_t;

extern fake_hal_state_t fake_hal;
extern fake_sensors_state_t fake_sensors;
extern cansat_devices_status_t fake_devices_init_status;
extern cansat_ground_reference_t fake_ground_calibration;
extern int fake_ground_cal_result;
extern uint8_t fake_sd_memory[FAKE_SD_SECTORS][512];
extern uint8_t fake_sd_written[FAKE_SD_SECTORS];
extern int fake_sd_write_result;
extern int fake_sd_read_result;
extern int fake_sd_read_flip_offset;
extern uint32_t fake_sd_write_count;

void fake_hal_reset(void);
void fake_devices_reset(void);

#define TEST_ASSERT(condition) \
  do { \
    if (!(condition)) { \
      fprintf(stderr, "  %s:%d: assertion failed: %s\n", \
              __FILE__, __LINE__, #condition); \
      return 1; \
    } \
  } while (0)
