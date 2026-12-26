#pragma once

#include "bsec_interface.h"

#include <stdint.h>

/* What the fake library tells the pipeline to do and what it received. */
typedef struct
{
  bsec_library_return_t init_result;
  bsec_library_return_t config_result;
  bsec_library_return_t subscription_result;
  bsec_library_return_t control_result;
  bsec_library_return_t steps_result;

  /* Settings bsec_sensor_control() hands back; next_call is relative. */
  bsec_bme_settings_t settings;
  int64_t next_call_ns;

  /* Outputs bsec_do_steps() returns. */
  bsec_output_t outputs[8];
  uint8_t output_count;

  uint8_t init_calls;
  uint8_t config_calls;
  uint8_t subscription_calls;
  uint8_t control_calls;
  uint8_t steps_calls;
  uint32_t config_bytes;
  uint32_t work_buffer_bytes;
  uint8_t requested_count;
  uint8_t requested_ids[12];
  float requested_rates[12];
  int64_t last_control_ns;
  int64_t last_steps_ns;
  int64_t previous_steps_ns;
  uint8_t stamp_errors;       /* do_steps() calls whose timestamp did not increase */
  float last_input[32];       /* last signal per physical sensor id */
  uint32_t input_count[32];   /* how often each physical sensor id was supplied */
} fake_bsec_state_t;

extern fake_bsec_state_t fake_bsec;

/* Reset to the behaviour of the air-quality solution. */
void fake_bsec_reset(void);
