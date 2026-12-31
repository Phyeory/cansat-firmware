#pragma once

#include "stm32g4xx_hal.h"
#include "cansat_devices.h"
#include "cansat_ground_cal.h"

#include <stdint.h>
#include <stdio.h>

#define FAKE_SD_SECTORS 8192U

/* Test double for the Bosch BSEC library; see fake_bsec.c. */
#if CANSAT_BSEC_AVAILABLE
#include "fake_bsec.h"
#endif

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
  uint8_t rx_packet[256];
  uint8_t rx_packet_len;
  uint8_t rx_packet_ready;
  uint32_t spi_calls;
  uint32_t gpio_writes;
  uint32_t delay_calls;
  uint32_t pcd_start_calls;
  uint32_t pcd_pma_calls;
  uint32_t pcd_open_calls;
  uint32_t pcd_tx_calls;
  uint32_t pcd_rx_calls;
  uint32_t pcd_stall_calls;
  uint32_t pcd_address;
  uint8_t pcd_last_tx_ep;
  uint8_t pcd_last_tx[512];
  uint16_t pcd_last_tx_len;
  uint8_t pcd_last_rx_ep;
  uint8_t *pcd_last_rx_buffer;
  uint16_t pcd_last_rx_len;
  uint32_t pcd_rx_count;
} fake_hal_state_t;

typedef struct
{
  int bmp_result;
  bmp581_data_t bmp;
  int bme_start_result;
  int bme_result;
  uint8_t bme_zero_reads;
  bme688_data_t bme;
  /* Heater scan (bme688_start_scan / bme688_read_scan): what was programmed
   * and how many readings are waiting. */
  int bme_config_result;
  int bme_scan_start_result;
  int bme_scan_result;         /* -1 makes bme688_read_scan fail. */
  uint8_t bme_scan_ready;      /* readings bme688_read_scan hands out. */
  bme688_data_t bme_scan;      /* the reading handed out. */
  uint8_t bme_scan_step;       /* heater step of the first reading handed out. */
  uint8_t bme_scan_count;      /* readings handed out since the reset. */
  uint8_t bme_scan_start_calls;
  uint8_t bme_configure_calls;
  uint8_t bme_sleep_calls;
  uint8_t bme_scan_os_temp;
  uint8_t bme_scan_os_pres;
  uint8_t bme_scan_os_hum;
  uint8_t bme_scan_steps;
  uint16_t bme_scan_temp_c[BME688_HEATER_STEPS];
  uint16_t bme_scan_repeats[BME688_HEATER_STEPS];
  uint16_t bme_heater_temp_c;  /* last bme688_set_heater_step() */
  uint16_t bme_heater_dur_ms;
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
void fake_hal_set_rx_packet(const uint8_t *data, uint16_t len);
void fake_devices_reset(void);

#define TEST_ASSERT(condition) \
  do { \
    if (!(condition)) { \
      fprintf(stderr, "  %s:%d: assertion failed: %s\n", \
              __FILE__, __LINE__, #condition); \
      return 1; \
    } \
  } while (0)
