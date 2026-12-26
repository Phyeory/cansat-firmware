#pragma once

#include "stm32g4xx_hal.h"
#include "bme68x.h"

/* Heater steps the sensor can run in one parallel-mode profile. */
#define BME688_HEATER_STEPS 10U
/* Time base of one repeat of a parallel-mode heater step. The driver sets the
 * step's shared heater wait so that one repeat lasts this long: a step of
 * N repeats then takes N * BME688_SCAN_STEP_MS, which is the 140 ms time base
 * of the Bosch heater profiles. */
#define BME688_SCAN_STEP_MS 140U

typedef struct
{
  SPI_HandleTypeDef *spi;
  GPIO_TypeDef *cs_port;
  uint16_t cs_pin;
  struct bme68x_dev dev;
  struct bme68x_conf conf;
  uint8_t poll_only; /* 1 while a reading is only checked for; see bme688_read. */
} bme688_t;

typedef struct
{
  float temp_c;
  float pressure_hpa;
  float rh_pct;
  float gas_resistance_ohm;
  uint8_t gas_valid;   /* 1 when gas_resistance_ohm is a valid gas reading. */
  uint8_t heat_stable; /* 1 when the heater reached its target temperature. */
  uint8_t heater_step; /* Heater profile step that produced the reading. */
} bme688_data_t;

int bme688_init(bme688_t *dev, SPI_HandleTypeDef *spi, GPIO_TypeDef *cs_port, uint16_t cs_pin);

/* Forced mode: one T/P/H/gas reading at a single heater step. */
int bme688_start(bme688_t *dev);
/* Return 1 when a sample is read, 0 if no new sample is ready, or -1 on error.
 * Never blocks. */
int bme688_read(bme688_t *dev, bme688_data_t *data);
int bme688_configure(bme688_t *dev, uint8_t os_temp, uint8_t os_pres, uint8_t os_hum);
int bme688_set_heater_step(bme688_t *dev, uint16_t temp_c, uint16_t dur_ms);
/* Time in ms from a forced-mode trigger until the reading is complete. */
uint32_t bme688_forced_duration_ms(bme688_t *dev, uint16_t heater_dur_ms);

/* Parallel mode: the sensor repeats a heater profile by itself and stores one
 * reading per repeat. Step i is held at temp_c[i] for repeats[i] repeats of
 * BME688_SCAN_STEP_MS each, and its readings carry heater_step = i. */
int bme688_start_scan(bme688_t *dev,
                      uint8_t os_temp,
                      uint8_t os_pres,
                      uint8_t os_hum,
                      const uint16_t *temp_c,
                      const uint16_t *repeats,
                      uint8_t steps);
/* Copy up to max_samples new readings (oldest first). Returns the number
 * copied, 0 when none are ready, or -1 on error. Never blocks. */
int bme688_read_scan(bme688_t *dev, bme688_data_t *data, uint8_t max_samples);
int bme688_sleep(bme688_t *dev);
