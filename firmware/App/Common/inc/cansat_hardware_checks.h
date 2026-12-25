#pragma once

#include "cansat_devices.h"

#include <stdint.h>

/* Reserved raw sector used by the SD readback self-check. */
#define CANSAT_SD_CHECK_LBA 1024U

typedef struct
{
  uint8_t sensors_ok;
  uint8_t bmp581_ok;
  uint8_t bme688_ok;
  uint8_t lsm6dsv_ok;
  uint8_t mlx90395_ok;
  uint8_t sht45_ok;
  uint8_t gnss_ok;
  uint8_t sd_readback_ok;
  uint8_t radio_ok;
  uint8_t servo1_ok;
  uint8_t servo2_ok;
} cansat_hardware_check_t;

int cansat_check_bmp581(bmp581_t *dev);
int cansat_check_bme688(bme688_t *dev);
int cansat_check_lsm6dsv(lsm6dsv_t *dev);
int cansat_check_mlx90395(mlx90395_t *dev);
int cansat_check_sht45(sht45_t *dev);
int cansat_check_sensor_readings(cansat_devices_t *devices,
                                 cansat_hardware_check_t *result);
int cansat_check_gnss(max_m10s_t *gnss, uint32_t now_ms);
int cansat_check_sd_readback(sdcard_t *sd, uint32_t lba);
int cansat_check_radio(radio_t *radio);
int cansat_check_servo_travel(servo_t *servo);
int cansat_hardware_checks_run(cansat_devices_t *devices,
                               cansat_hardware_check_t *result);
