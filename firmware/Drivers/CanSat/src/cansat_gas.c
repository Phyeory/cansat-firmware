#include "cansat_gas.h"

#include <stddef.h>
#include <string.h>

#if CANSAT_BSEC_AVAILABLE
#include "bsec_interface.h"
#endif

/* At most one gas failure is reported per second so a persistent fault cannot
 * flood the telemetry queue. */
#define CANSAT_GAS_ERROR_PERIOD_MS 1000U

/* Bosch standard heater profile HP-354 (BME AI-Studio manual, document
 * BST-BME688-AN001): ten temperature steps held for a number of repeats of a
 * 140 ms time base, 77 repeats (10.8 s) for the whole profile. */
static const uint16_t cansat_gas_hp_temp_c[BME688_HEATER_STEPS] =
{
  320U, 100U, 100U, 100U, 200U, 200U, 200U, 320U, 320U, 320U
};
static const uint16_t cansat_gas_hp_repeats[BME688_HEATER_STEPS] =
{
  5U, 2U, 10U, 30U, 5U, 5U, 5U, 5U, 5U, 5U
};

static int start_raw_scan(cansat_gas_t *gas);
#if CANSAT_BSEC_AVAILABLE
static int bsec_feed(cansat_gas_t *gas, const bme688_data_t *sample);
static int bsec_service(cansat_gas_t *gas);
#endif

static void report_error(cansat_gas_t *gas, uint8_t code)
{
  if ((gas->last_error == 0U) &&
      ((uint32_t)(gas->time_ms - gas->last_error_ms) >= CANSAT_GAS_ERROR_PERIOD_MS))
  {
    gas->last_error = code;
    gas->last_error_ms = gas->time_ms;
  }
}

static void queue_push(cansat_gas_t *gas, const cansat_gas_sample_t *sample)
{
  uint8_t index;

  if (gas->queue_count >= CANSAT_GAS_QUEUE_DEPTH)
  {
    /* Full: drop the oldest reading so the newest ones are still logged. */
    gas->queue_head = (uint8_t)((gas->queue_head + 1U) % CANSAT_GAS_QUEUE_DEPTH);
    gas->queue_count--;
  }
  index = (uint8_t)((gas->queue_head + gas->queue_count) % CANSAT_GAS_QUEUE_DEPTH);
  gas->queue[index] = *sample;
  gas->queue_count++;
}

static uint16_t step_temperature(const cansat_gas_t *gas, uint8_t step)
{
  return (step < gas->profile_len) ? gas->profile_temp_c[step] : 0U;
}

static void handle_sample(cansat_gas_t *gas, const bme688_data_t *sample)
{
  cansat_gas_sample_t queued;

  queued.sample = *sample;
  queued.heater_temp_c = step_temperature(gas, sample->heater_step);
  queue_push(gas, &queued);

#if CANSAT_BSEC_AVAILABLE
  /* A BSEC failure leaves the heater profile running so readings are still logged. */
  if ((gas->mode == CANSAT_GAS_MODE_BSEC) && (bsec_feed(gas, sample) != 0))
  {
    gas->last_error = CANSAT_GAS_ERROR_BSEC;
    if (start_raw_scan(gas) != 0)
    {
      report_error(gas, CANSAT_GAS_ERROR_READ);
    }
  }
#endif
}

static void reset_session(cansat_gas_t *gas)
{
  gas->time_valid = 0U;
  gas->time_ms = 0U;
  gas->last_poll_ms = 0U;
  gas->next_call_ms = 0U;
  gas->forced_pending = 0U;
  gas->forced_ready_ms = 0U;
  gas->forced_deadline_ms = 0U;
  gas->last_feed_ms = 0U;
  gas->last_error = 0U;
  /* Dated one period before the start, so a failure right after starting
   * is reported. */
  gas->last_error_ms = 0U - (uint32_t)CANSAT_GAS_ERROR_PERIOD_MS;
  gas->bsec_status = 0;
  gas->process_data = 0U;
  gas->queue_head = 0U;
  gas->queue_count = 0U;
  gas->output_fresh = 0U;
  memset(&gas->output, 0, sizeof(gas->output));
}

/* Run the Bosch heater profile without BSEC. The sensor steps through it by
 * itself and stores one reading per repeat. */
static int start_raw_scan(cansat_gas_t *gas)
{
  for (uint8_t i = 0U; i < BME688_HEATER_STEPS; i++)
  {
    gas->profile_temp_c[i] = cansat_gas_hp_temp_c[i];
    gas->profile_repeats[i] = cansat_gas_hp_repeats[i];
  }
  gas->profile_len = BME688_HEATER_STEPS;
  gas->forced_pending = 0U;
  gas->mode = CANSAT_GAS_MODE_SCAN;
  gas->op_mode = BME68X_PARALLEL_MODE;
  /* The oversampling Bosch's own gas-scan solution asks for. */
  gas->os_temp = BME68X_OS_2X;
  gas->os_pres = BME68X_OS_16X;
  gas->os_hum = BME68X_OS_1X;

  return bme688_start_scan(gas->sensor, gas->os_temp, gas->os_pres, gas->os_hum,
                           cansat_gas_hp_temp_c, cansat_gas_hp_repeats,
                           BME688_HEATER_STEPS);
}

/* Read the forced measurement BSEC triggered once it is due. A reading that
 * has not arrived CANSAT_GAS_STEP_TIMEOUT_MS after its expected end is given
 * up; BSEC triggers the next one. */
static void forced_service(cansat_gas_t *gas)
{
  bme688_data_t sample;
  int result;

  if (gas->forced_pending == 0U)
  {
    return;
  }
  if ((int32_t)(gas->time_ms - gas->forced_ready_ms) < 0)
  {
    return; /* The measurement is still running. */
  }

  result = bme688_read(gas->sensor, &sample);
  if (result > 0)
  {
    gas->forced_pending = 0U;
    handle_sample(gas, &sample);
    return;
  }

  /* result < 0 is a failed read; result == 0 is a reading that has not
   * arrived, which only counts as failed at the deadline. */
  if ((result < 0) || ((int32_t)(gas->time_ms - gas->forced_deadline_ms) >= 0))
  {
    report_error(gas, CANSAT_GAS_ERROR_READ);
    gas->forced_pending = 0U;
  }
}

#if CANSAT_BSEC_AVAILABLE

#if (CANSAT_GAS_BSEC_SOLUTION == 1U) && (CANSAT_GAS_BSEC_SUPPLY_V == 33U)
#define CANSAT_GAS_BSEC_CONFIG_FILE "bme688_sel_33v_3s_4d.txt"
#elif (CANSAT_GAS_BSEC_SOLUTION == 1U) && (CANSAT_GAS_BSEC_SUPPLY_V == 18U)
#define CANSAT_GAS_BSEC_CONFIG_FILE "bme688_sel_18v_3s_4d.txt"
#elif (CANSAT_GAS_BSEC_SOLUTION == 2U)
/* Example two-class model shipped by Bosch; replace with a config string
 * trained in BME AI-Studio for the gases of interest. */
#define CANSAT_GAS_BSEC_CONFIG_FILE "FieldAir_HandSanitizer.txt"
#else
#error "CANSAT_GAS_BSEC_SOLUTION must be 1 or 2, and CANSAT_GAS_BSEC_SUPPLY_V must be 33 or 18."
#endif

/* Bosch configuration string installed by third_party/bsec2/fetch_bsec2.sh. */
static const uint8_t bsec_config[] =
{
#include CANSAT_GAS_BSEC_CONFIG_FILE
};

static uint8_t bsec_work_buffer[BSEC_MAX_WORKBUFFER_SIZE];

/* Outputs requested from BSEC. Only gas-driven outputs may share a sample
 * rate, so the air-quality and gas-scan solutions are alternatives. */
#if CANSAT_GAS_BSEC_SOLUTION == 1U
static const bsec_sensor_configuration_t bsec_subscription[] =
{
  {BSEC_SAMPLE_RATE_LP, BSEC_OUTPUT_IAQ},
  {BSEC_SAMPLE_RATE_LP, BSEC_OUTPUT_STATIC_IAQ},
  {BSEC_SAMPLE_RATE_LP, BSEC_OUTPUT_CO2_EQUIVALENT},
  {BSEC_SAMPLE_RATE_LP, BSEC_OUTPUT_BREATH_VOC_EQUIVALENT},
  {BSEC_SAMPLE_RATE_LP, BSEC_OUTPUT_GAS_PERCENTAGE},
  {BSEC_SAMPLE_RATE_LP, BSEC_OUTPUT_COMPENSATED_GAS},
  {BSEC_SAMPLE_RATE_LP, BSEC_OUTPUT_STABILIZATION_STATUS},
  {BSEC_SAMPLE_RATE_LP, BSEC_OUTPUT_RUN_IN_STATUS}
};
#else
static const bsec_sensor_configuration_t bsec_subscription[] =
{
  {BSEC_SAMPLE_RATE_SCAN, BSEC_OUTPUT_GAS_ESTIMATE_1},
  {BSEC_SAMPLE_RATE_SCAN, BSEC_OUTPUT_GAS_ESTIMATE_2},
  {BSEC_SAMPLE_RATE_SCAN, BSEC_OUTPUT_GAS_ESTIMATE_3},
  {BSEC_SAMPLE_RATE_SCAN, BSEC_OUTPUT_GAS_ESTIMATE_4}
};
#endif

static int start_bsec(cansat_gas_t *gas)
{
  bsec_sensor_configuration_t required[BSEC_MAX_PHYSICAL_SENSOR];
  uint8_t n_required = BSEC_MAX_PHYSICAL_SENSOR;
  bsec_library_return_t status;

  status = bsec_init();
  if (status == BSEC_OK)
  {
    status = bsec_set_configuration(bsec_config, (uint32_t)sizeof(bsec_config),
                                    bsec_work_buffer,
                                    (uint32_t)sizeof(bsec_work_buffer));
  }
  if (status == BSEC_OK)
  {
    status = bsec_update_subscription(bsec_subscription,
                                      (uint8_t)(sizeof(bsec_subscription) /
                                                sizeof(bsec_subscription[0])),
                                      required, &n_required);
  }

  gas->bsec_status = (int8_t)status;
  return (status == BSEC_OK) ? 0 : -1;
}

static void store_output(cansat_gas_t *gas, const bsec_output_t *output)
{
  uint8_t id = output->sensor_id;

  switch (id)
  {
  case BSEC_OUTPUT_IAQ:
    gas->output.iaq = output->signal;
    gas->output.iaq_accuracy = output->accuracy;
    gas->output.valid_mask |= CANSAT_BSEC_VALID_IAQ;
    break;
  case BSEC_OUTPUT_STATIC_IAQ:
    gas->output.static_iaq = output->signal;
    gas->output.valid_mask |= CANSAT_BSEC_VALID_STATIC_IAQ;
    break;
  case BSEC_OUTPUT_CO2_EQUIVALENT:
    gas->output.co2_equivalent_ppm = output->signal;
    gas->output.valid_mask |= CANSAT_BSEC_VALID_CO2;
    break;
  case BSEC_OUTPUT_BREATH_VOC_EQUIVALENT:
    gas->output.breath_voc_equivalent_ppm = output->signal;
    gas->output.valid_mask |= CANSAT_BSEC_VALID_VOC;
    break;
  case BSEC_OUTPUT_GAS_PERCENTAGE:
    gas->output.gas_percentage = output->signal;
    gas->output.valid_mask |= CANSAT_BSEC_VALID_GAS_PERCENTAGE;
    break;
  case BSEC_OUTPUT_COMPENSATED_GAS:
    gas->output.compensated_gas_ohm = output->signal;
    gas->output.valid_mask |= CANSAT_BSEC_VALID_COMP_GAS;
    break;
  case BSEC_OUTPUT_STABILIZATION_STATUS:
    gas->output.stabilization_status = (uint8_t)output->signal;
    gas->output.valid_mask |= CANSAT_BSEC_VALID_STABILIZED;
    break;
  case BSEC_OUTPUT_RUN_IN_STATUS:
    gas->output.run_in_status = (uint8_t)output->signal;
    gas->output.valid_mask |= CANSAT_BSEC_VALID_RUN_IN;
    break;
  default:
    if ((id >= BSEC_OUTPUT_GAS_ESTIMATE_1) && (id <= BSEC_OUTPUT_GAS_ESTIMATE_4))
    {
      gas->output.gas_estimate[id - BSEC_OUTPUT_GAS_ESTIMATE_1] = output->signal;
      gas->output.gas_estimate_accuracy = output->accuracy;
      gas->output.valid_mask |= CANSAT_BSEC_VALID_GAS_ESTIMATE |
                               CANSAT_BSEC_VALID_GAS_EST_ACC;
    }
    break;
  }
}

/* Pass one reading to BSEC, following the sequence of the official Bosch
 * Bsec2 Arduino wrapper: the whole reading is supplied only together with a
 * valid gas value, and every input carries the same timestamp. */
static int bsec_feed(cansat_gas_t *gas, const bme688_data_t *sample)
{
  bsec_input_t inputs[BSEC_MAX_PHYSICAL_SENSOR];
  bsec_output_t outputs[BSEC_NUMBER_OUTPUTS];
  uint32_t process = gas->process_data;
  uint32_t stamp_ms;
  uint8_t n_inputs = 0U;
  uint8_t n_outputs = BSEC_NUMBER_OUTPUTS;

  if ((sample->gas_valid == 0U) || (process == 0U))
  {
    return 0;
  }

  /* Timestamps must increase between calls; two readings drained in one poll
   * are kept 1 ms apart. */
  stamp_ms = (gas->time_ms > gas->last_feed_ms) ? gas->time_ms : (gas->last_feed_ms + 1U);
  gas->last_feed_ms = stamp_ms;

  if ((process & BSEC_PROCESS_TEMPERATURE) != 0U)
  {
    inputs[n_inputs].sensor_id = BSEC_INPUT_TEMPERATURE;
    inputs[n_inputs].signal = sample->temp_c;
    inputs[n_inputs].signal_dimensions = 1U;
    inputs[n_inputs].time_stamp = (int64_t)stamp_ms * 1000000;
    n_inputs++;
  }
  if ((process & BSEC_PROCESS_HUMIDITY) != 0U)
  {
    inputs[n_inputs].sensor_id = BSEC_INPUT_HUMIDITY;
    inputs[n_inputs].signal = sample->rh_pct;
    inputs[n_inputs].signal_dimensions = 1U;
    inputs[n_inputs].time_stamp = (int64_t)stamp_ms * 1000000;
    n_inputs++;
  }
  if ((process & BSEC_PROCESS_PRESSURE) != 0U)
  {
    /* BSEC documents this input in pascal (bsec_datatypes.h). */
    inputs[n_inputs].sensor_id = BSEC_INPUT_PRESSURE;
    inputs[n_inputs].signal = sample->pressure_hpa * 100.0f;
    inputs[n_inputs].signal_dimensions = 1U;
    inputs[n_inputs].time_stamp = (int64_t)stamp_ms * 1000000;
    n_inputs++;
  }
  if ((process & (1U << (BSEC_INPUT_HEATSOURCE - 1))) != 0U)
  {
    /* No known heat source next to the sensor. */
    inputs[n_inputs].sensor_id = BSEC_INPUT_HEATSOURCE;
    inputs[n_inputs].signal = 0.0f;
    inputs[n_inputs].signal_dimensions = 1U;
    inputs[n_inputs].time_stamp = (int64_t)stamp_ms * 1000000;
    n_inputs++;
  }
  if ((process & BSEC_PROCESS_GAS) != 0U)
  {
    inputs[n_inputs].sensor_id = BSEC_INPUT_GASRESISTOR;
    inputs[n_inputs].signal = sample->gas_resistance_ohm;
    inputs[n_inputs].signal_dimensions = 1U;
    inputs[n_inputs].time_stamp = (int64_t)stamp_ms * 1000000;
    n_inputs++;
  }
  if ((process & BSEC_PROCESS_PROFILE_PART) != 0U)
  {
    inputs[n_inputs].sensor_id = BSEC_INPUT_PROFILE_PART;
    inputs[n_inputs].signal = (gas->op_mode == BME68X_FORCED_MODE) ? 0.0f : (float)sample->heater_step;
    inputs[n_inputs].signal_dimensions = 1U;
    inputs[n_inputs].time_stamp = (int64_t)stamp_ms * 1000000;
    n_inputs++;
  }
  if (n_inputs == 0U)
  {
    return 0;
  }

  gas->bsec_status = (int8_t)bsec_do_steps(inputs, n_inputs, outputs, &n_outputs);
  if (gas->bsec_status < BSEC_OK)
  {
    return -1;
  }
  for (uint8_t i = 0U; i < n_outputs; i++)
  {
    store_output(gas, &outputs[i]);
  }
  if (n_outputs != 0U)
  {
    gas->output_fresh = 1U;
  }
  return 0;
}

/* Hand the settings BSEC asked for to the sensor. The sensor is reconfigured
 * only when something changed, so a running heater profile is not interrupted. */
static int apply_settings(cansat_gas_t *gas, const bsec_bme_settings_t *settings)
{
  uint8_t changed;
  uint8_t steps = settings->heater_profile_len;

  if (steps > BME688_HEATER_STEPS)
  {
    return -1;
  }

  changed = ((settings->op_mode != gas->op_mode) ||
             (settings->temperature_oversampling != gas->os_temp) ||
             (settings->pressure_oversampling != gas->os_pres) ||
             (settings->humidity_oversampling != gas->os_hum)) ? 1U : 0U;

  if (settings->op_mode == BME68X_PARALLEL_MODE)
  {
    /* The profile durations are repeat counts and go to the sensor unchanged. */
    if ((changed != 0U) || (steps != gas->profile_len))
    {
      changed = 1U;
    }
    else
    {
      for (uint8_t i = 0U; i < steps; i++)
      {
        if ((settings->heater_temperature_profile[i] != gas->profile_temp_c[i]) ||
            (settings->heater_duration_profile[i] != gas->profile_repeats[i]))
        {
          changed = 1U;
        }
      }
    }
    if (changed != 0U)
    {
      uint16_t temps[BME688_HEATER_STEPS];
      uint16_t counts[BME688_HEATER_STEPS];

      for (uint8_t i = 0U; i < steps; i++)
      {
        temps[i] = settings->heater_temperature_profile[i];
        counts[i] = settings->heater_duration_profile[i];
      }
      if ((steps == 0U) ||
          (bme688_start_scan(gas->sensor, settings->temperature_oversampling,
                             settings->pressure_oversampling,
                             settings->humidity_oversampling, temps, counts,
                             steps) != 0))
      {
        return -1;
      }
      for (uint8_t i = 0U; i < steps; i++)
      {
        gas->profile_temp_c[i] = temps[i];
        gas->profile_repeats[i] = counts[i];
      }
      gas->profile_len = steps;
    }
  }
  else if ((settings->op_mode == BME68X_FORCED_MODE) && (changed != 0U))
  {
    if (bme688_configure(gas->sensor, settings->temperature_oversampling,
                         settings->pressure_oversampling,
                         settings->humidity_oversampling) != 0)
    {
      return -1;
    }
  }
  else if ((settings->op_mode == BME68X_SLEEP_MODE) && (changed != 0U))
  {
    if (bme688_sleep(gas->sensor) != 0)
    {
      return -1;
    }
  }

  gas->op_mode = settings->op_mode;
  gas->os_temp = settings->temperature_oversampling;
  gas->os_pres = settings->pressure_oversampling;
  gas->os_hum = settings->humidity_oversampling;
  gas->process_data = settings->process_data;

  if ((settings->op_mode == BME68X_FORCED_MODE) && (settings->trigger_measurement != 0U))
  {
    if ((bme688_set_heater_step(gas->sensor, settings->heater_temperature,
                                settings->heater_duration) != 0) ||
        (bme688_start(gas->sensor) != 0))
    {
      return -1;
    }
    /* A forced measurement is heater step 0; remember its settings so the
     * reading is logged with the right heater temperature. */
    gas->profile_len = 1U;
    gas->profile_temp_c[0] = settings->heater_temperature;
    gas->profile_repeats[0] = settings->heater_duration;
    gas->forced_ready_ms = gas->time_ms +
        bme688_forced_duration_ms(gas->sensor, settings->heater_duration);
    gas->forced_deadline_ms = gas->forced_ready_ms + CANSAT_GAS_STEP_TIMEOUT_MS;
    gas->forced_pending = 1U;
  }
  return 0;
}

static int bsec_service(cansat_gas_t *gas)
{
  bsec_bme_settings_t settings;

  if (gas->time_ms < gas->next_call_ms)
  {
    return 0;
  }

  gas->bsec_status = (int8_t)bsec_sensor_control((int64_t)gas->time_ms * 1000000, &settings);
  if (gas->bsec_status < BSEC_OK)
  {
    return -1;
  }
  gas->next_call_ms = (uint32_t)(settings.next_call / 1000000);
  return apply_settings(gas, &settings);
}

#endif /* CANSAT_BSEC_AVAILABLE */

int cansat_gas_init(cansat_gas_t *gas, bme688_t *sensor)
{
  if (gas == NULL)
  {
    return -1;
  }

  memset(gas, 0, sizeof(*gas));
  gas->sensor = sensor;
  gas->mode = CANSAT_GAS_MODE_OFF;
  gas->op_mode = BME68X_SLEEP_MODE;
  return 0;
}

int cansat_gas_set_active(cansat_gas_t *gas, uint8_t active)
{
  if (gas == NULL)
  {
    return -1;
  }

  if (active == 0U)
  {
    if ((gas->active != 0U) && (gas->sensor != NULL))
    {
      (void)bme688_sleep(gas->sensor);
    }
    gas->active = 0U;
    gas->mode = CANSAT_GAS_MODE_OFF;
    gas->op_mode = BME68X_SLEEP_MODE;
    gas->forced_pending = 0U;
    gas->queue_head = 0U;
    gas->queue_count = 0U;
    gas->output_fresh = 0U;
    gas->output.valid_mask = 0U;
    return 0;
  }

  if (gas->active != 0U)
  {
    return 0;
  }
  if (gas->sensor == NULL)
  {
    return -1;
  }

  reset_session(gas);

#if CANSAT_BSEC_AVAILABLE
  if (start_bsec(gas) == 0)
  {
    gas->mode = CANSAT_GAS_MODE_BSEC;
    gas->active = 1U;
    return 0;
  }
  gas->last_error = CANSAT_GAS_ERROR_BSEC;
#endif

  if (start_raw_scan(gas) != 0)
  {
    return -1;
  }
  gas->active = 1U;
  return 0;
}

void cansat_gas_update(cansat_gas_t *gas, uint32_t now_ms)
{
  bme688_data_t samples[3];
  int result;

  if ((gas == NULL) || (gas->active == 0U))
  {
    return;
  }

  if (gas->time_valid == 0U)
  {
    gas->last_tick_ms = now_ms;
    gas->last_poll_ms = now_ms - CANSAT_GAS_POLL_MS;
    gas->time_valid = 1U;
  }
  gas->time_ms += (uint32_t)(now_ms - gas->last_tick_ms);
  gas->last_tick_ms = now_ms;
  if ((uint32_t)(now_ms - gas->last_poll_ms) < CANSAT_GAS_POLL_MS)
  {
    return;
  }
  gas->last_poll_ms = now_ms;

#if CANSAT_BSEC_AVAILABLE
  /* A BSEC failure leaves the heater profile running so readings are still logged. */
  if ((gas->mode == CANSAT_GAS_MODE_BSEC) && (bsec_service(gas) != 0))
  {
    gas->last_error = CANSAT_GAS_ERROR_BSEC;
    if (start_raw_scan(gas) != 0)
    {
      report_error(gas, CANSAT_GAS_ERROR_READ);
    }
  }
#endif

  if (gas->op_mode == BME68X_PARALLEL_MODE)
  {
    result = bme688_read_scan(gas->sensor, samples, 3U);
    if (result < 0)
    {
      report_error(gas, CANSAT_GAS_ERROR_READ);
      return;
    }
    for (int i = 0; i < result; i++)
    {
      handle_sample(gas, &samples[i]);
    }
  }
  else
  {
    forced_service(gas);
  }
}

uint8_t cansat_gas_take_sample(cansat_gas_t *gas, cansat_gas_sample_t *sample)
{
  if ((gas == NULL) || (sample == NULL) || (gas->queue_count == 0U))
  {
    return 0U;
  }

  *sample = gas->queue[gas->queue_head];
  gas->queue_head = (uint8_t)((gas->queue_head + 1U) % CANSAT_GAS_QUEUE_DEPTH);
  gas->queue_count--;
  return 1U;
}

uint8_t cansat_gas_take_output(cansat_gas_t *gas, cansat_bsec_output_t *output)
{
  if ((gas == NULL) || (output == NULL) || (gas->output_fresh == 0U))
  {
    return 0U;
  }

  *output = gas->output;
  gas->output_fresh = 0U;
  gas->output.valid_mask = 0U;
  return 1U;
}

uint8_t cansat_gas_take_error(cansat_gas_t *gas)
{
  uint8_t code;

  if (gas == NULL)
  {
    return 0U;
  }

  code = gas->last_error;
  gas->last_error = 0U;
  return code;
}

uint8_t cansat_gas_mode(const cansat_gas_t *gas)
{
  return (gas != NULL) ? gas->mode : CANSAT_GAS_MODE_OFF;
}
