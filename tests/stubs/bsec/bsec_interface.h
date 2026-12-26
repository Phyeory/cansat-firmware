/* Test double for the interface of the Bosch BSEC library (bsec_interface.h
 * and bsec_datatypes.h). Hand-written for these tests from the published
 * interface; not Bosch software and not a Bosch file. It declares only what
 * the gas pipeline uses. fake_bsec.c implements it. */
#pragma once

#include <stdint.h>

#define BSEC_VERSION_MAJOR 2
#define BSEC_VERSION_MINOR 6
#define BSEC_VERSION_PATCH 1
#define BSEC_VERSION_BUILD 0
#define BSEC_MAX_WORKBUFFER_SIZE     (4096U)
#define BSEC_MAX_PHYSICAL_SENSOR     (8U)
#define BSEC_MAX_PROPERTY_BLOB_SIZE  (1943U)
#define BSEC_NUMBER_OUTPUTS          (23U)

#define BSEC_SAMPLE_RATE_DISABLED    (65535.0f)
#define BSEC_SAMPLE_RATE_ULP         (0.0033333f)
#define BSEC_SAMPLE_RATE_CONT        (1.0f)
#define BSEC_SAMPLE_RATE_LP          (0.33333f)
#define BSEC_SAMPLE_RATE_SCAN        (0.055556f)

/* Physical sensor inputs. */
enum bsec_physical_sensor
{
  BSEC_INPUT_PRESSURE = 1,
  BSEC_INPUT_HUMIDITY = 2,
  BSEC_INPUT_TEMPERATURE = 3,
  BSEC_INPUT_GASRESISTOR = 4,
  BSEC_INPUT_HEATSOURCE = 14,
  BSEC_INPUT_DISABLE_BASELINE_TRACKER = 23,
  BSEC_INPUT_PROFILE_PART = 24
};

/* Virtual sensor outputs. */
enum bsec_virtual_sensor
{
  BSEC_OUTPUT_IAQ = 1,
  BSEC_OUTPUT_STATIC_IAQ = 2,
  BSEC_OUTPUT_CO2_EQUIVALENT = 3,
  BSEC_OUTPUT_BREATH_VOC_EQUIVALENT = 4,
  BSEC_OUTPUT_STABILIZATION_STATUS = 12,
  BSEC_OUTPUT_RUN_IN_STATUS = 13,
  BSEC_OUTPUT_COMPENSATED_GAS = 18,
  BSEC_OUTPUT_GAS_PERCENTAGE = 21,
  BSEC_OUTPUT_GAS_ESTIMATE_1 = 22,
  BSEC_OUTPUT_GAS_ESTIMATE_2 = 23,
  BSEC_OUTPUT_GAS_ESTIMATE_3 = 24,
  BSEC_OUTPUT_GAS_ESTIMATE_4 = 25
};

/* Return codes: negative values are errors, positive values warnings. */
enum bsec_library_return
{
  BSEC_OK = 0,
  BSEC_E_DOSTEPS_VALUELIMITS = -2,
  BSEC_W_DOSTEPS_TSINTRADIFFOUTOFRANGE = 4,
  BSEC_E_SU_SAMPLERATELIMITS = -12,
  BSEC_E_CONFIG_FAIL = -33,
  BSEC_E_CONFIG_CRCMISMATCH = -36,
  BSEC_E_CONFIG_EMPTY = -37,
  BSEC_E_CONFIG_INSUFFICIENTWORKBUFFER = -38,
  BSEC_W_SC_CALL_TIMING_VIOLATION = 100
};
typedef enum bsec_library_return bsec_library_return_t;

typedef struct
{
  uint8_t major;
  uint8_t minor;
  uint8_t major_bugfix;
  uint8_t minor_bugfix;
} bsec_version_t;

typedef struct
{
  int64_t time_stamp;
  float signal;
  uint8_t signal_dimensions;
  uint8_t sensor_id;
} bsec_input_t;

typedef struct
{
  int64_t time_stamp;
  float signal;
  uint8_t signal_dimensions;
  uint8_t sensor_id;
  uint8_t accuracy;
} bsec_output_t;

typedef struct
{
  float sample_rate;
  uint8_t sensor_id;
} bsec_sensor_configuration_t;

/* Sensor settings BSEC asks for. op_mode uses the sensor API's numbers:
 * 0 sleep, 1 forced, 2 parallel. */
typedef struct
{
  int64_t next_call;
  uint32_t process_data;
  uint16_t heater_temperature;
  uint16_t heater_duration;
  uint16_t heater_temperature_profile[10];
  uint16_t heater_duration_profile[10];
  uint8_t heater_profile_len;
  uint8_t run_gas;
  uint8_t pressure_oversampling;
  uint8_t temperature_oversampling;
  uint8_t humidity_oversampling;
  uint8_t trigger_measurement;
  uint8_t op_mode;
} bsec_bme_settings_t;

/* Inputs requested for the next reading, by physical sensor id. */
#define BSEC_PROCESS_PRESSURE       (1U << (BSEC_INPUT_PRESSURE - 1))
#define BSEC_PROCESS_TEMPERATURE    (1U << (BSEC_INPUT_TEMPERATURE - 1))
#define BSEC_PROCESS_HUMIDITY       (1U << (BSEC_INPUT_HUMIDITY - 1))
#define BSEC_PROCESS_GAS            (1U << (BSEC_INPUT_GASRESISTOR - 1))
#define BSEC_PROCESS_PROFILE_PART   (1U << (BSEC_INPUT_PROFILE_PART - 1))

bsec_library_return_t bsec_init(void);
bsec_library_return_t bsec_set_configuration(const uint8_t *serialized_settings,
                                             uint32_t n_serialized_settings,
                                             uint8_t *work_buffer,
                                             uint32_t n_work_buffer);
bsec_library_return_t bsec_update_subscription(const bsec_sensor_configuration_t *requested_virtual_sensors,
                                               uint8_t n_requested_virtual_sensors,
                                               bsec_sensor_configuration_t *required_sensor_settings,
                                               uint8_t *n_required_sensor_settings);
bsec_library_return_t bsec_sensor_control(const int64_t time_stamp,
                                          bsec_bme_settings_t *sensor_settings);
bsec_library_return_t bsec_do_steps(const bsec_input_t *inputs,
                                    const uint8_t n_inputs,
                                    bsec_output_t *outputs,
                                    uint8_t *n_outputs);
