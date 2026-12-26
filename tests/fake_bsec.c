#include "fake_bsec.h"

#include <string.h>

fake_bsec_state_t fake_bsec;

void fake_bsec_reset(void)
{
  memset(&fake_bsec, 0, sizeof(fake_bsec));
  /* As the real library asks for the air-quality solution: one forced
   * measurement every 3 s at 380 degC, without pressure. */
  fake_bsec.settings.op_mode = 1U;
  fake_bsec.settings.trigger_measurement = 1U;
  fake_bsec.settings.run_gas = 1U;
  fake_bsec.settings.heater_temperature = 380U;
  fake_bsec.settings.heater_duration = 1000U;
  fake_bsec.settings.temperature_oversampling = 2U;
  fake_bsec.settings.pressure_oversampling = 0U;
  fake_bsec.settings.humidity_oversampling = 1U;
  fake_bsec.settings.process_data = BSEC_PROCESS_TEMPERATURE | BSEC_PROCESS_HUMIDITY |
                                    BSEC_PROCESS_GAS;
  fake_bsec.next_call_ns = INT64_C(3000000000);
  fake_bsec.previous_steps_ns = -1;
}

bsec_library_return_t bsec_init(void)
{
  fake_bsec.init_calls++;
  return fake_bsec.init_result;
}

bsec_library_return_t bsec_set_configuration(const uint8_t *serialized_settings,
                                             uint32_t n_serialized_settings,
                                             uint8_t *work_buffer,
                                             uint32_t n_work_buffer)
{
  fake_bsec.config_calls++;
  fake_bsec.config_bytes = n_serialized_settings;
  fake_bsec.work_buffer_bytes = n_work_buffer;
  if ((serialized_settings == NULL) || (work_buffer == NULL) ||
      (n_serialized_settings == 0U))
  {
    return BSEC_E_CONFIG_EMPTY;
  }
  return fake_bsec.config_result;
}

bsec_library_return_t bsec_update_subscription(const bsec_sensor_configuration_t *requested,
                                               uint8_t n_requested,
                                               bsec_sensor_configuration_t *required,
                                               uint8_t *n_required)
{
  fake_bsec.subscription_calls++;
  fake_bsec.requested_count = n_requested;
  if (n_requested > 12U)
  {
    return BSEC_E_SU_SAMPLERATELIMITS;
  }
  for (uint8_t i = 0U; i < n_requested; i++)
  {
    fake_bsec.requested_ids[i] = requested[i].sensor_id;
    fake_bsec.requested_rates[i] = requested[i].sample_rate;
    required[i] = requested[i];
  }
  *n_required = n_requested;
  return fake_bsec.subscription_result;
}

bsec_library_return_t bsec_sensor_control(const int64_t time_stamp,
                                          bsec_bme_settings_t *sensor_settings)
{
  fake_bsec.control_calls++;
  fake_bsec.last_control_ns = time_stamp;
  *sensor_settings = fake_bsec.settings;
  sensor_settings->next_call = time_stamp + fake_bsec.next_call_ns;
  return fake_bsec.control_result;
}

bsec_library_return_t bsec_do_steps(const bsec_input_t *inputs,
                                    const uint8_t n_inputs,
                                    bsec_output_t *outputs,
                                    uint8_t *n_outputs)
{
  fake_bsec.steps_calls++;
  if ((inputs == NULL) || (n_inputs == 0U) || (outputs == NULL) || (n_outputs == NULL))
  {
    return BSEC_E_DOSTEPS_VALUELIMITS;
  }
  fake_bsec.last_steps_ns = inputs[0].time_stamp;
  if (inputs[0].time_stamp <= fake_bsec.previous_steps_ns)
  {
    fake_bsec.stamp_errors++;
  }
  fake_bsec.previous_steps_ns = inputs[0].time_stamp;
  for (uint8_t i = 0U; i < n_inputs; i++)
  {
    fake_bsec.last_input[inputs[i].sensor_id] = inputs[i].signal;
    fake_bsec.input_count[inputs[i].sensor_id]++;
  }
  for (uint8_t i = 0U; i < n_inputs; i++)
  {
    if ((inputs[i].time_stamp != inputs[0].time_stamp) ||
        (inputs[i].signal_dimensions != 1U))
    {
      fake_bsec.stamp_errors++;
    }
  }
  if (fake_bsec.steps_result < BSEC_OK)
  {
    return fake_bsec.steps_result;
  }
  for (uint8_t i = 0U; (i < fake_bsec.output_count) && (i < *n_outputs); i++)
  {
    outputs[i] = fake_bsec.outputs[i];
  }
  *n_outputs = (fake_bsec.output_count < *n_outputs) ? fake_bsec.output_count : *n_outputs;
  return fake_bsec.steps_result;
}
