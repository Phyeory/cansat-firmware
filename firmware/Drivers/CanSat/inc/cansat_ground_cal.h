#pragma once

#include "cansat_devices.h"

#include <stdint.h>

#define CANSAT_GROUND_BMP_SAMPLES   5U
#define CANSAT_GROUND_BME_SAMPLES   3U
#define CANSAT_GROUND_SHT_SAMPLES   3U

typedef struct
{
  float pressure_hpa;
  float bmp_pressure_hpa;
  float bme_pressure_hpa;
  float temperature_c;
  float humidity_pct;
  float gas_resistance_ohm;
  uint8_t pressure_valid;
  uint8_t gas_valid;
} cansat_ground_reference_t;

int cansat_calibrate_ground(cansat_devices_t *devices,
                            cansat_ground_reference_t *reference);
