#pragma once

#include "cansat_devices.h"

#include <stdint.h>

typedef struct cansat_state_machine cansat_state_machine_t;

typedef enum
{
  CANSAT_FRAME_BMP581_VALID = (1U << 0),
  CANSAT_FRAME_BME688_VALID = (1U << 1),
  CANSAT_FRAME_LSM6DSV_VALID = (1U << 2),
  CANSAT_FRAME_MLX90395_VALID = (1U << 3),
  CANSAT_FRAME_SHT45_VALID = (1U << 4),
  CANSAT_FRAME_GNSS_VALID = (1U << 5)
} cansat_frame_valid_t;

typedef struct cansat_frame
{
  uint32_t t_ms;
  uint32_t seq;
  uint8_t valid_mask;
  bmp581_data_t bmp581;
  bme688_data_t bme688;
  lsm6dsv_data_t imu;
  mlx90395_data_t mag;
  sht45_data_t sht45;
  double lat_deg;
  double lon_deg;
  float gps_alt_m;
  uint8_t sats;
} cansat_frame_t;

void cansat_frame_capture(cansat_frame_t *frame,
                          cansat_devices_t *devices,
                          cansat_state_machine_t *state);
