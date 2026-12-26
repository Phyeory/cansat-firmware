#pragma once

#include "bme688.h"

#include <stdint.h>

/* Gas pipeline options. Each may be overridden from the build settings. */
/* 1 = run the Bosch BSEC library when it is installed (third_party/bsec2),
 * 0 = always run the raw heater scan only. */
#ifndef CANSAT_GAS_USE_BSEC
#define CANSAT_GAS_USE_BSEC        1U
#endif
/* BME688 supply voltage, which selects the Bosch BSEC configuration string:
 * 33 = 3.3 V, 18 = 1.8 V. */
#ifndef CANSAT_GAS_BSEC_SUPPLY_V
#define CANSAT_GAS_BSEC_SUPPLY_V   33U
#endif
/* BSEC solution: 1 = air quality (IAQ, VOC and CO2 equivalents every 3 s),
 * 2 = gas-scan classification (class probabilities every 18 s). */
#ifndef CANSAT_GAS_BSEC_SOLUTION
#define CANSAT_GAS_BSEC_SOLUTION   1U
#endif
/* How often the sensor is checked for a completed heater step. */
#define CANSAT_GAS_POLL_MS         50U
/* A forced measurement that has produced no reading this long after its
 * expected end is given up and the next heater step is started. */
#define CANSAT_GAS_STEP_TIMEOUT_MS 500U
/* Heater-step readings waiting to be logged. */
#define CANSAT_GAS_QUEUE_DEPTH     8U

/* BSEC is an optional add-in under Bosch's click-through licence and is never
 * committed to this repository (see third_party/bsec2/README.md). It is used
 * only when its headers have been installed on the include path. */
#if !defined(CANSAT_BSEC_AVAILABLE) && defined(__has_include)
#if __has_include("bsec_interface.h")
#define CANSAT_BSEC_AVAILABLE 1
#endif
#endif
#ifndef CANSAT_BSEC_AVAILABLE
#define CANSAT_BSEC_AVAILABLE 0
#endif
#if CANSAT_GAS_USE_BSEC == 0U
#undef CANSAT_BSEC_AVAILABLE
#define CANSAT_BSEC_AVAILABLE 0
#endif

/* Where the gas readings come from. */
#define CANSAT_GAS_MODE_OFF  0U
#define CANSAT_GAS_MODE_SCAN 1U /* Bosch heater profile HP-354, run by the sensor itself. */
#define CANSAT_GAS_MODE_BSEC 2U /* BSEC drives the heater and processes the readings. */

/* Failure codes returned by cansat_gas_take_error(). */
#define CANSAT_GAS_ERROR_READ 0x01U /* Reading the sensor failed. */
#define CANSAT_GAS_ERROR_BSEC 0x02U /* A Bosch BSEC call failed; the heater scan runs instead. */

/* Bits in cansat_bsec_output_t.valid_mask naming the fields that were produced. */
#define CANSAT_BSEC_VALID_IAQ            (1U << 0)
#define CANSAT_BSEC_VALID_STATIC_IAQ     (1U << 1)
#define CANSAT_BSEC_VALID_CO2            (1U << 2)
#define CANSAT_BSEC_VALID_VOC            (1U << 3)
#define CANSAT_BSEC_VALID_GAS_PERCENTAGE (1U << 4)
#define CANSAT_BSEC_VALID_COMP_GAS       (1U << 5)
#define CANSAT_BSEC_VALID_STABILIZED     (1U << 6)
#define CANSAT_BSEC_VALID_RUN_IN         (1U << 7)
#define CANSAT_BSEC_VALID_GAS_ESTIMATE   (1U << 8)
#define CANSAT_BSEC_VALID_GAS_EST_ACC    (1U << 9)

/* One completed heater step. */
typedef struct
{
  bme688_data_t sample;
  uint16_t heater_temp_c;
} cansat_gas_sample_t;

/* BSEC outputs produced since the previous cansat_gas_take_output() call. */
typedef struct
{
  float iaq;                       /* Indoor-air-quality index, 0-500. */
  uint8_t iaq_accuracy;            /* 0 unreliable .. 3 high. */
  float static_iaq;                /* Unscaled indoor-air-quality estimate. */
  float co2_equivalent_ppm;        /* CO2-equivalent estimate [ppm]. */
  float breath_voc_equivalent_ppm; /* Breath-VOC concentration estimate [ppm]. */
  float gas_percentage;            /* Position between the lowest and highest gas level seen [%]. */
  float compensated_gas_ohm;       /* Gas resistance corrected for temperature and humidity [ohm]. */
  uint8_t stabilization_status;    /* 1 once the gas element has stabilised. */
  uint8_t run_in_status;           /* 1 once the power-on run-in has finished. */
  float gas_estimate[4];           /* Gas-scan class probabilities, 0-1. */
  uint8_t gas_estimate_accuracy;   /* 0 collecting features, 3 prediction available. */
  uint16_t valid_mask;             /* CANSAT_BSEC_VALID_* bits for the fields above. */
} cansat_bsec_output_t;

typedef struct
{
  bme688_t *sensor;
  uint8_t active;
  uint8_t mode;            /* CANSAT_GAS_MODE_* */
  uint8_t time_valid;      /* 1 once the tick source has been read. */
  uint32_t last_tick_ms;
  uint32_t time_ms;        /* Milliseconds since gas sampling started. */
  uint32_t last_poll_ms;
  uint8_t op_mode;         /* Sensor operation mode applied (BME68X_*_MODE). */
  uint8_t os_temp;
  uint8_t os_pres;
  uint8_t os_hum;
  uint8_t profile_len;     /* Steps in profile_temp_c and profile_repeats. */
  uint16_t profile_temp_c[BME688_HEATER_STEPS];
  uint16_t profile_repeats[BME688_HEATER_STEPS]; /* Repeats of 140 ms per step; for a forced measurement, its heater time in ms. */
  uint32_t process_data;   /* BSEC_PROCESS_* bits requested for the next reading. */
  uint32_t next_call_ms;   /* When BSEC is asked for new sensor settings. */
  uint8_t forced_pending;  /* A forced measurement has been triggered and not read. */
  uint32_t forced_ready_ms;
  uint32_t forced_deadline_ms;
  uint32_t last_feed_ms;
  int8_t bsec_status;      /* Last BSEC return code. */
  uint8_t last_error;      /* Nonzero failure code waiting to be reported. */
  uint32_t last_error_ms;  /* When the last failure was reported. */
  cansat_gas_sample_t queue[CANSAT_GAS_QUEUE_DEPTH];
  uint8_t queue_head;
  uint8_t queue_count;
  cansat_bsec_output_t output;
  uint8_t output_fresh;
} cansat_gas_t;

/* Bind the pipeline to an initialised sensor. Nothing is started. */
int cansat_gas_init(cansat_gas_t *gas, bme688_t *sensor);
/* Start or stop gas sampling. Starting uses BSEC when it is installed and
 * otherwise the Bosch heater profile. Returns 0 on success, -1 on failure. */
int cansat_gas_set_active(cansat_gas_t *gas, uint8_t active);
/* Service the sensor and BSEC. Call from the main loop; never blocks. */
void cansat_gas_update(cansat_gas_t *gas, uint32_t now_ms);
/* Copy and remove the oldest queued heater-step reading. Returns 1 when one
 * was copied, 0 when none is queued. */
uint8_t cansat_gas_take_sample(cansat_gas_t *gas, cansat_gas_sample_t *sample);
/* Copy the BSEC outputs produced since the last call. Returns 1 when any are
 * present, 0 when there are none. */
uint8_t cansat_gas_take_output(cansat_gas_t *gas, cansat_bsec_output_t *output);
/* Return and clear the last failure code; 0 when nothing failed. */
uint8_t cansat_gas_take_error(cansat_gas_t *gas);
uint8_t cansat_gas_mode(const cansat_gas_t *gas);
