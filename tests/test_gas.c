#include "test_support.h"
#include "tests.h"

#include "cansat_gas.h"

#include <string.h>

/* The sensor functions are faked, so only the handle is needed. */
static bme688_t sensor;

/* Start the pipeline on the Bosch heater profile in every build. */
static int start_scan(cansat_gas_t *gas)
{
#if CANSAT_BSEC_AVAILABLE
  fake_bsec.init_result = BSEC_E_CONFIG_FAIL;
#endif
  return cansat_gas_set_active(gas, 1U);
}

static uint8_t count_until_idle(cansat_gas_t *gas, uint8_t expected)
{
  cansat_gas_sample_t sample;
  uint8_t taken = 0U;

  while (taken < (expected + 2U))
  {
    if (cansat_gas_take_sample(gas, &sample) != 1U)
    {
      break;
    }
    taken++;
  }
  return taken;
}

/* Without the BSEC library the sensor runs Bosch's standard heater profile by
 * itself and every repeat of every step is logged with its step number. */
int test_gas_scan_profile(void)
{
  static const uint16_t temps[BME688_HEATER_STEPS] =
      {320U, 100U, 100U, 100U, 200U, 200U, 200U, 320U, 320U, 320U};
  static const uint16_t repeats[BME688_HEATER_STEPS] =
      {5U, 2U, 10U, 30U, 5U, 5U, 5U, 5U, 5U, 5U};
  cansat_gas_t gas;
  cansat_gas_sample_t sample;
  cansat_bsec_output_t output;
  uint8_t start_calls;

  TEST_ASSERT(cansat_gas_init(NULL, &sensor) == -1);
  TEST_ASSERT(cansat_gas_set_active(NULL, 1U) == -1);
  TEST_ASSERT(cansat_gas_init(&gas, NULL) == 0);
  TEST_ASSERT(cansat_gas_set_active(&gas, 1U) == -1);
  TEST_ASSERT(cansat_gas_init(&gas, &sensor) == 0);
  TEST_ASSERT(gas.mode == CANSAT_GAS_MODE_OFF);
  TEST_ASSERT(cansat_gas_mode(&gas) == CANSAT_GAS_MODE_OFF);

  TEST_ASSERT(start_scan(&gas) == 0);
  TEST_ASSERT(gas.mode == CANSAT_GAS_MODE_SCAN);
  TEST_ASSERT(gas.op_mode == BME68X_PARALLEL_MODE);
#if CANSAT_BSEC_AVAILABLE
  TEST_ASSERT(fake_bsec.init_calls == 1U);
  TEST_ASSERT(cansat_gas_take_error(&gas) == CANSAT_GAS_ERROR_BSEC);
  TEST_ASSERT(cansat_gas_take_error(&gas) == 0U);
#endif
  TEST_ASSERT(fake_sensors.bme_scan_start_calls == 1U);
  TEST_ASSERT(fake_sensors.bme_scan_steps == BME688_HEATER_STEPS);
  TEST_ASSERT(fake_sensors.bme_scan_os_temp == BME68X_OS_2X);
  TEST_ASSERT(fake_sensors.bme_scan_os_pres == BME68X_OS_16X);
  TEST_ASSERT(fake_sensors.bme_scan_os_hum == BME68X_OS_1X);
  for (uint8_t i = 0U; i < BME688_HEATER_STEPS; i++)
  {
    TEST_ASSERT(fake_sensors.bme_scan_temp_c[i] == temps[i]);
    TEST_ASSERT(fake_sensors.bme_scan_repeats[i] == repeats[i]);
  }

  /* First poll: readings of steps 0 and 1, logged with their temperatures. */
  fake_sensors.bme_scan = fake_sensors.bme;
  fake_sensors.bme_scan_ready = 2U;
  fake_sensors.bme_scan_step = 0U;
  cansat_gas_update(&gas, 100U);
  TEST_ASSERT(fake_sensors.bme_scan_count == 2U);
  TEST_ASSERT(gas.queue_count == 2U);
  TEST_ASSERT(cansat_gas_take_sample(&gas, &sample) == 1U);
  TEST_ASSERT(sample.sample.heater_step == 0U);
  TEST_ASSERT(sample.heater_temp_c == 320U);
  TEST_ASSERT(sample.sample.gas_resistance_ohm == 80000.0f);
  TEST_ASSERT(sample.sample.rh_pct == 45.0f);
  TEST_ASSERT(cansat_gas_take_sample(&gas, &sample) == 1U);
  TEST_ASSERT(sample.sample.heater_step == 1U);
  TEST_ASSERT(sample.heater_temp_c == 100U);
  TEST_ASSERT(cansat_gas_take_sample(&gas, &sample) == 0U);

  /* The sensor is polled every 50 ms, not on every call. */
  fake_sensors.bme_scan_ready = 1U;
  cansat_gas_update(&gas, 120U);
  TEST_ASSERT(fake_sensors.bme_scan_count == 2U);
  cansat_gas_update(&gas, 150U);
  TEST_ASSERT(fake_sensors.bme_scan_count == 3U);
  TEST_ASSERT(cansat_gas_take_sample(&gas, &sample) == 1U);
  TEST_ASSERT(sample.sample.heater_step == 2U);

  /* More readings than queue places: the oldest are dropped, the newest
   * eight stay in order. */
  fake_sensors.bme_scan_ready = 10U;
  cansat_gas_update(&gas, 200U);
  cansat_gas_update(&gas, 250U);
  cansat_gas_update(&gas, 300U);
  cansat_gas_update(&gas, 350U);
  TEST_ASSERT(fake_sensors.bme_scan_count == 13U);
  TEST_ASSERT(gas.queue_count == CANSAT_GAS_QUEUE_DEPTH);
  TEST_ASSERT(cansat_gas_take_sample(&gas, &sample) == 1U);
  TEST_ASSERT(sample.sample.heater_step == 5U);
  TEST_ASSERT(count_until_idle(&gas, 7U) == 7U);
  gas.queue_count = 0U;

  /* A failed read is reported, at most once a second. */
  fake_sensors.bme_scan_result = -1;
  cansat_gas_update(&gas, 400U);
  TEST_ASSERT(cansat_gas_take_error(&gas) == CANSAT_GAS_ERROR_READ);
  cansat_gas_update(&gas, 450U);
  cansat_gas_update(&gas, 900U);
  TEST_ASSERT(cansat_gas_take_error(&gas) == 0U);
  cansat_gas_update(&gas, 1450U);
  TEST_ASSERT(cansat_gas_take_error(&gas) == CANSAT_GAS_ERROR_READ);
  fake_sensors.bme_scan_result = 0;

  /* Stopping puts the sensor to sleep and forgets what is queued. */
  TEST_ASSERT(cansat_gas_set_active(&gas, 0U) == 0);
  TEST_ASSERT(fake_sensors.bme_sleep_calls == 1U);
  TEST_ASSERT(gas.mode == CANSAT_GAS_MODE_OFF);
  TEST_ASSERT(gas.op_mode == BME68X_SLEEP_MODE);
  TEST_ASSERT(cansat_gas_take_sample(&gas, &sample) == 0U);
  fake_sensors.bme_scan_ready = 2U;
  cansat_gas_update(&gas, 2000U);
  TEST_ASSERT(fake_sensors.bme_scan_count == 13U);

  /* Starting twice changes nothing, and a profile that cannot start fails. */
  TEST_ASSERT(start_scan(&gas) == 0);
  start_calls = fake_sensors.bme_scan_start_calls;
  TEST_ASSERT(start_scan(&gas) == 0);
  TEST_ASSERT(fake_sensors.bme_scan_start_calls == start_calls);
  TEST_ASSERT(cansat_gas_set_active(&gas, 0U) == 0);
  TEST_ASSERT(cansat_gas_set_active(&gas, 0U) == 0);
  TEST_ASSERT(fake_sensors.bme_sleep_calls == 2U);
  fake_sensors.bme_scan_start_result = -1;
  TEST_ASSERT(start_scan(&gas) == -1);
  TEST_ASSERT(cansat_gas_take_sample(&gas, &sample) == 0U);
  TEST_ASSERT(cansat_gas_mode(&gas) == CANSAT_GAS_MODE_SCAN);
  fake_sensors.bme_scan_start_result = 0;

  TEST_ASSERT(cansat_gas_take_sample(NULL, &sample) == 0U);
  TEST_ASSERT(cansat_gas_take_sample(&gas, NULL) == 0U);
  TEST_ASSERT(cansat_gas_take_output(NULL, &output) == 0U);
  TEST_ASSERT(cansat_gas_take_output(&gas, NULL) == 0U);
  TEST_ASSERT(cansat_gas_take_output(&gas, &output) == 0U);
  TEST_ASSERT(cansat_gas_take_error(NULL) == 0U);
  TEST_ASSERT(cansat_gas_mode(NULL) == CANSAT_GAS_MODE_OFF);
  cansat_gas_update(NULL, 0U);
  return 0;
}

#if CANSAT_BSEC_AVAILABLE

static int start_bsec(cansat_gas_t *gas)
{
  TEST_ASSERT(cansat_gas_init(gas, &sensor) == 0);
  TEST_ASSERT(cansat_gas_set_active(gas, 1U) == 0);
  TEST_ASSERT(gas->mode == CANSAT_GAS_MODE_BSEC);
  TEST_ASSERT(gas->bsec_status == BSEC_OK);
  return 0;
}

/* The sequence the Bosch library expects: configure once, ask for settings,
 * do what they say, feed each reading. */
int test_gas_bsec_air_quality(void)
{
  cansat_gas_t gas;
  cansat_gas_sample_t sample;
  cansat_bsec_output_t output;

  TEST_ASSERT(start_bsec(&gas) == 0);
  TEST_ASSERT(fake_bsec.init_calls == 1U);
  TEST_ASSERT(fake_bsec.config_calls == 1U);
  /* The configuration string has the size the real library accepts. */
  TEST_ASSERT(fake_bsec.config_bytes == BSEC_MAX_PROPERTY_BLOB_SIZE);
  TEST_ASSERT(fake_bsec.work_buffer_bytes == BSEC_MAX_WORKBUFFER_SIZE);
  TEST_ASSERT(fake_bsec.subscription_calls == 1U);
#if CANSAT_GAS_BSEC_SOLUTION == 1U
  TEST_ASSERT(fake_bsec.requested_count == 8U);
  TEST_ASSERT(fake_bsec.requested_ids[0] == BSEC_OUTPUT_IAQ);
  TEST_ASSERT(fake_bsec.requested_rates[0] == BSEC_SAMPLE_RATE_LP);
  TEST_ASSERT(fake_bsec.requested_ids[7] == BSEC_OUTPUT_RUN_IN_STATUS);
#else
  TEST_ASSERT(fake_bsec.requested_count == 4U);
  TEST_ASSERT(fake_bsec.requested_ids[0] == BSEC_OUTPUT_GAS_ESTIMATE_1);
  TEST_ASSERT(fake_bsec.requested_ids[3] == BSEC_OUTPUT_GAS_ESTIMATE_4);
  TEST_ASSERT(fake_bsec.requested_rates[3] == BSEC_SAMPLE_RATE_SCAN);
#endif
  /* Nothing is asked of the library until the first update. */
  TEST_ASSERT(fake_bsec.control_calls == 0U);
  TEST_ASSERT(fake_sensors.bme_configure_calls == 0U);

#if CANSAT_GAS_BSEC_SOLUTION == 1U
  /* First poll: settings are requested and the forced measurement triggered. */
  fake_sensors.bme_start_result = 0;
  fake_sensors.bme_result = 1;
  cansat_gas_update(&gas, 100U);
  TEST_ASSERT(fake_bsec.control_calls == 1U);
  TEST_ASSERT(fake_bsec.last_control_ns == 0);
  TEST_ASSERT(gas.op_mode == BME68X_FORCED_MODE);
  TEST_ASSERT(fake_sensors.bme_configure_calls == 1U);
  TEST_ASSERT(fake_sensors.bme_heater_temp_c == 380U);
  TEST_ASSERT(fake_sensors.bme_heater_dur_ms == 1000U);
  TEST_ASSERT(gas.forced_pending == 1U);
  TEST_ASSERT(gas.forced_ready_ms == 1043U);
  TEST_ASSERT(gas.next_call_ms == 3000U);

  /* Before the measurement is due nothing is read or fed. */
  cansat_gas_update(&gas, 1100U);
  TEST_ASSERT(fake_bsec.steps_calls == 0U);

  /* Due: the reading is fed with temperature, humidity and gas only. */
  cansat_gas_update(&gas, 1200U);
  TEST_ASSERT(gas.forced_pending == 0U);
  TEST_ASSERT(fake_bsec.steps_calls == 1U);
  TEST_ASSERT(fake_bsec.last_steps_ns == INT64_C(1100000000));
  TEST_ASSERT(fake_bsec.stamp_errors == 0U);
  TEST_ASSERT(fake_bsec.input_count[BSEC_INPUT_TEMPERATURE] == 1U);
  TEST_ASSERT(fake_bsec.input_count[BSEC_INPUT_HUMIDITY] == 1U);
  TEST_ASSERT(fake_bsec.input_count[BSEC_INPUT_GASRESISTOR] == 1U);
  TEST_ASSERT(fake_bsec.input_count[BSEC_INPUT_PRESSURE] == 0U);
  TEST_ASSERT(fake_bsec.last_input[BSEC_INPUT_TEMPERATURE] == 21.8f);
  TEST_ASSERT(fake_bsec.last_input[BSEC_INPUT_HUMIDITY] == 45.0f);
  TEST_ASSERT(fake_bsec.last_input[BSEC_INPUT_GASRESISTOR] == 80000.0f);

  /* It is logged with the heater BSEC asked for. */
  TEST_ASSERT(cansat_gas_take_sample(&gas, &sample) == 1U);
  TEST_ASSERT(sample.sample.heater_step == 0U);
  TEST_ASSERT(sample.heater_temp_c == 380U);
  TEST_ASSERT(sample.sample.rh_pct == 45.0f);
  TEST_ASSERT(cansat_gas_take_output(&gas, &output) == 0U);

  /* Outputs arrive with the next reading, three seconds later. */
  memset(fake_bsec.outputs, 0, sizeof(fake_bsec.outputs));
  fake_bsec.outputs[0].sensor_id = BSEC_OUTPUT_IAQ;
  fake_bsec.outputs[0].signal = 25.0f;
  fake_bsec.outputs[0].accuracy = 2U;
  fake_bsec.outputs[1].sensor_id = BSEC_OUTPUT_CO2_EQUIVALENT;
  fake_bsec.outputs[1].signal = 500.0f;
  fake_bsec.outputs[2].sensor_id = BSEC_OUTPUT_RUN_IN_STATUS;
  fake_bsec.outputs[2].signal = 1.0f;
  fake_bsec.output_count = 3U;
  cansat_gas_update(&gas, 3100U);
  TEST_ASSERT(fake_bsec.control_calls == 2U);
  TEST_ASSERT(fake_bsec.last_control_ns == INT64_C(3000000000));
  TEST_ASSERT(fake_sensors.bme_configure_calls == 1U);
  TEST_ASSERT(fake_sensors.bme_heater_temp_c == 380U);
  cansat_gas_update(&gas, 4200U);
  TEST_ASSERT(fake_bsec.steps_calls == 2U);
  TEST_ASSERT(fake_bsec.stamp_errors == 0U);
  TEST_ASSERT(cansat_gas_take_output(&gas, &output) == 1U);
  TEST_ASSERT(output.valid_mask == ((uint16_t)CANSAT_BSEC_VALID_IAQ |
                                    (uint16_t)CANSAT_BSEC_VALID_CO2 |
                                    (uint16_t)CANSAT_BSEC_VALID_RUN_IN));
  TEST_ASSERT(output.iaq == 25.0f);
  TEST_ASSERT(output.iaq_accuracy == 2U);
  TEST_ASSERT(output.co2_equivalent_ppm == 500.0f);
  TEST_ASSERT(output.run_in_status == 1U);
  TEST_ASSERT(cansat_gas_take_output(&gas, &output) == 0U);

  /* A reading without a valid gas value is logged but not fed to BSEC. */
  fake_sensors.bme.gas_valid = 0U;
  cansat_gas_update(&gas, 6100U);
  cansat_gas_update(&gas, 7150U);
  TEST_ASSERT(fake_bsec.steps_calls == 2U);
  TEST_ASSERT(cansat_gas_take_sample(&gas, &sample) == 1U);
  fake_sensors.bme.gas_valid = 1U;

  /* A measurement that never completes is given up half a second late. */
  fake_sensors.bme_result = 0;
  cansat_gas_update(&gas, 9100U);
  TEST_ASSERT(gas.forced_ready_ms == 10043U);
  TEST_ASSERT(gas.forced_deadline_ms == 10543U);
  cansat_gas_update(&gas, 10200U);
  TEST_ASSERT(gas.forced_pending == 1U);
  TEST_ASSERT(cansat_gas_take_error(&gas) == 0U);
  cansat_gas_update(&gas, 10700U);
  TEST_ASSERT(gas.forced_pending == 0U);
  TEST_ASSERT(cansat_gas_take_error(&gas) == CANSAT_GAS_ERROR_READ);
  fake_sensors.bme_result = 1;

  /* When BSEC asks for pressure it is given pascal, as its header says. */
  fake_bsec.settings.process_data = BSEC_PROCESS_PRESSURE | BSEC_PROCESS_TEMPERATURE |
                                    BSEC_PROCESS_HUMIDITY | BSEC_PROCESS_GAS |
                                    BSEC_PROCESS_PROFILE_PART |
                                    (1U << (BSEC_INPUT_HEATSOURCE - 1));
  cansat_gas_update(&gas, 12100U);
  TEST_ASSERT(fake_bsec.control_calls == 5U);
  cansat_gas_update(&gas, 13250U);
  TEST_ASSERT(fake_bsec.steps_calls == 3U);
  TEST_ASSERT(fake_bsec.last_input[BSEC_INPUT_PRESSURE] == 1013.0f * 100.0f);
  TEST_ASSERT(fake_bsec.last_input[BSEC_INPUT_HEATSOURCE] == 0.0f);
  TEST_ASSERT(fake_bsec.last_input[BSEC_INPUT_PROFILE_PART] == 0.0f);
#else
  /* First poll: the sensor is started on the profile BSEC hands back. */
  fake_bsec.settings.op_mode = 2U;
  fake_bsec.settings.trigger_measurement = 1U;
  fake_bsec.settings.temperature_oversampling = 2U;
  fake_bsec.settings.pressure_oversampling = 5U;
  fake_bsec.settings.humidity_oversampling = 1U;
  fake_bsec.settings.heater_profile_len = 10U;
  fake_bsec.settings.process_data = BSEC_PROCESS_PRESSURE | BSEC_PROCESS_TEMPERATURE |
                                    BSEC_PROCESS_HUMIDITY | BSEC_PROCESS_GAS |
                                    BSEC_PROCESS_PROFILE_PART;
  /* The real library asks to be consulted every 35 ms in this mode. */
  fake_bsec.next_call_ns = INT64_C(35000000);
  for (uint8_t i = 0U; i < 10U; i++)
  {
    fake_bsec.settings.heater_temperature_profile[i] = (uint16_t)(100U + 20U * i);
    fake_bsec.settings.heater_duration_profile[i] = (uint16_t)(i + 1U);
  }
  cansat_gas_update(&gas, 100U);
  TEST_ASSERT(fake_bsec.control_calls == 1U);
  TEST_ASSERT(fake_bsec.last_control_ns == 0);
  TEST_ASSERT(gas.op_mode == BME68X_PARALLEL_MODE);
  TEST_ASSERT(fake_sensors.bme_scan_start_calls == 1U);
  TEST_ASSERT(fake_sensors.bme_scan_steps == 10U);
  TEST_ASSERT(fake_sensors.bme_scan_os_temp == 2U);
  TEST_ASSERT(fake_sensors.bme_scan_os_pres == 5U);
  TEST_ASSERT(fake_sensors.bme_scan_os_hum == 1U);
  TEST_ASSERT(fake_sensors.bme_scan_temp_c[7] == 240U);
  TEST_ASSERT(fake_sensors.bme_scan_repeats[7] == 8U);
  TEST_ASSERT(fake_sensors.bme_heater_dur_ms == 0U);

  /* Readings of steps 3 and 4 are logged and fed with their step number. */
  fake_sensors.bme_scan = fake_sensors.bme;
  fake_sensors.bme_scan_step = 3U;
  fake_sensors.bme_scan_ready = 2U;
  fake_bsec.outputs[0].sensor_id = BSEC_OUTPUT_GAS_ESTIMATE_2;
  fake_bsec.outputs[0].signal = 0.75f;
  fake_bsec.outputs[0].accuracy = 3U;
  fake_bsec.output_count = 1U;
  cansat_gas_update(&gas, 150U);
  TEST_ASSERT(fake_bsec.steps_calls == 2U);
  TEST_ASSERT(fake_bsec.stamp_errors == 0U);
  TEST_ASSERT(fake_bsec.last_steps_ns == INT64_C(51000000));
  TEST_ASSERT(fake_bsec.control_calls == 2U);
  TEST_ASSERT(fake_bsec.input_count[BSEC_INPUT_PROFILE_PART] == 2U);
  TEST_ASSERT(fake_bsec.last_input[BSEC_INPUT_PROFILE_PART] == 4.0f);
  TEST_ASSERT(fake_bsec.input_count[BSEC_INPUT_PRESSURE] == 2U);
  TEST_ASSERT(fake_bsec.last_input[BSEC_INPUT_PRESSURE] == 1013.0f * 100.0f);
  TEST_ASSERT(cansat_gas_take_sample(&gas, &sample) == 1U);
  TEST_ASSERT(sample.sample.heater_step == 3U);
  TEST_ASSERT(sample.heater_temp_c == 160U);
  TEST_ASSERT(cansat_gas_take_sample(&gas, &sample) == 1U);
  TEST_ASSERT(sample.sample.heater_step == 4U);
  TEST_ASSERT(sample.heater_temp_c == 180U);
  TEST_ASSERT(cansat_gas_take_output(&gas, &output) == 1U);
  TEST_ASSERT(output.valid_mask == ((uint16_t)CANSAT_BSEC_VALID_GAS_ESTIMATE |
                                    (uint16_t)CANSAT_BSEC_VALID_GAS_EST_ACC));
  TEST_ASSERT(output.gas_estimate[1] == 0.75f);
  TEST_ASSERT(output.gas_estimate_accuracy == 3U);

  /* The same settings again leave the running profile alone. */
  cansat_gas_update(&gas, 200U);
  TEST_ASSERT(fake_bsec.control_calls == 3U);
  TEST_ASSERT(fake_sensors.bme_scan_start_calls == 1U);

  /* A failed read is reported and the pipeline keeps running. */
  fake_sensors.bme_scan_result = -1;
  cansat_gas_update(&gas, 250U);
  TEST_ASSERT(cansat_gas_take_error(&gas) == CANSAT_GAS_ERROR_READ);
  TEST_ASSERT(gas.mode == CANSAT_GAS_MODE_BSEC);
  fake_sensors.bme_scan_result = 0;

  /* A reading without a valid gas value is logged but not fed to BSEC. */
  fake_sensors.bme_scan.gas_valid = 0U;
  fake_sensors.bme_scan_step = 4U;
  fake_sensors.bme_scan_ready = 1U;
  cansat_gas_update(&gas, 300U);
  TEST_ASSERT(fake_bsec.steps_calls == 2U);
  TEST_ASSERT(cansat_gas_take_sample(&gas, &sample) == 1U);
#endif
  TEST_ASSERT(cansat_gas_take_error(&gas) == 0U);
  TEST_ASSERT(gas.mode == CANSAT_GAS_MODE_BSEC);
  return 0;
}

/* Any failure of the library is reported and leaves the Bosch heater profile
 * running, so readings are still logged. A warning code is not a failure. */
int test_gas_bsec_falls_back_to_scan(void)
{
  cansat_gas_t gas;
  cansat_gas_sample_t sample;
  bme688_data_t scan = fake_sensors.bme;

  /* The library refusing its configuration. */
  fake_bsec.config_result = BSEC_E_CONFIG_CRCMISMATCH;
  TEST_ASSERT(cansat_gas_init(&gas, &sensor) == 0);
  TEST_ASSERT(cansat_gas_set_active(&gas, 1U) == 0);
  TEST_ASSERT(gas.mode == CANSAT_GAS_MODE_SCAN);
  TEST_ASSERT(gas.bsec_status == BSEC_E_CONFIG_CRCMISMATCH);
  TEST_ASSERT(cansat_gas_take_error(&gas) == CANSAT_GAS_ERROR_BSEC);
  TEST_ASSERT(fake_sensors.bme_scan_start_calls == 1U);

  /* A failure while asking for settings. */
  fake_bsec_reset();
  fake_bsec.control_result = BSEC_E_SU_SAMPLERATELIMITS;
  TEST_ASSERT(cansat_gas_init(&gas, &sensor) == 0);
  TEST_ASSERT(cansat_gas_set_active(&gas, 1U) == 0);
  TEST_ASSERT(fake_sensors.bme_scan_start_calls == 1U);
  cansat_gas_update(&gas, 100U);
  TEST_ASSERT(gas.mode == CANSAT_GAS_MODE_SCAN);
  TEST_ASSERT(cansat_gas_take_error(&gas) == CANSAT_GAS_ERROR_BSEC);
  TEST_ASSERT(fake_sensors.bme_scan_start_calls == 2U);

  /* A failure while processing a reading: the reading is still logged. */
  fake_bsec_reset();
  fake_bsec.steps_result = BSEC_E_DOSTEPS_VALUELIMITS;
  fake_sensors.bme_start_result = 0;
  fake_sensors.bme_result = 1;
  TEST_ASSERT(cansat_gas_init(&gas, &sensor) == 0);
  TEST_ASSERT(cansat_gas_set_active(&gas, 1U) == 0);
  TEST_ASSERT(gas.mode == CANSAT_GAS_MODE_BSEC);
  cansat_gas_update(&gas, 100U);
  cansat_gas_update(&gas, 1200U);
  TEST_ASSERT(fake_bsec.steps_calls == 1U);
  TEST_ASSERT(gas.mode == CANSAT_GAS_MODE_SCAN);
  TEST_ASSERT(gas.op_mode == BME68X_PARALLEL_MODE);
  TEST_ASSERT(cansat_gas_take_error(&gas) == CANSAT_GAS_ERROR_BSEC);
  TEST_ASSERT(cansat_gas_take_sample(&gas, &sample) == 1U);
  TEST_ASSERT(sample.heater_temp_c == 380U);
  fake_sensors.bme_scan = scan;
  fake_sensors.bme_scan_ready = 1U;
  cansat_gas_update(&gas, 1300U);
  TEST_ASSERT(fake_sensors.bme_scan_count == 1U);

  /* A failed trigger of a measurement. */
  fake_bsec_reset();
  fake_sensors.bme_start_result = -1;
  TEST_ASSERT(cansat_gas_init(&gas, &sensor) == 0);
  TEST_ASSERT(cansat_gas_set_active(&gas, 1U) == 0);
  cansat_gas_update(&gas, 100U);
  TEST_ASSERT(gas.mode == CANSAT_GAS_MODE_SCAN);
  TEST_ASSERT(cansat_gas_take_error(&gas) == CANSAT_GAS_ERROR_BSEC);

  /* A warning code from the library is not a failure. */
  fake_bsec_reset();
  fake_sensors.bme_start_result = 0;
  fake_bsec.steps_result = BSEC_W_SC_CALL_TIMING_VIOLATION;
  TEST_ASSERT(cansat_gas_init(&gas, &sensor) == 0);
  TEST_ASSERT(cansat_gas_set_active(&gas, 1U) == 0);
  cansat_gas_update(&gas, 100U);
  cansat_gas_update(&gas, 1200U);
  TEST_ASSERT(fake_bsec.steps_calls == 1U);
  TEST_ASSERT(gas.mode == CANSAT_GAS_MODE_BSEC);
  TEST_ASSERT(gas.bsec_status == BSEC_W_SC_CALL_TIMING_VIOLATION);
  TEST_ASSERT(cansat_gas_take_error(&gas) == 0U);
  return 0;
}

#endif /* CANSAT_BSEC_AVAILABLE */
