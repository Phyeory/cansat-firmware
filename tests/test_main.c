#include <stdio.h>

#include "test_support.h"
#include "tests.h"

typedef struct
{
  const char *name;
  int (*function)(void);
} test_case_t;

static const test_case_t tests[] = {
    {"state_init_and_transitions", test_state_init_and_transitions},
    {"state_error_paths", test_state_error_paths},
    {"state_apogee_vote_tolerates_spikes", test_state_apogee_vote_tolerates_spikes},
    {"state_apogee_needs_sustained_drop", test_state_apogee_needs_sustained_drop},
    {"state_landing_holds_through_fix_dropouts", test_state_landing_holds_through_fix_dropouts},
#if CANSAT_BSEC_AVAILABLE
    {"gas_bsec_air_quality", test_gas_bsec_air_quality},
    {"gas_bsec_falls_back_to_scan", test_gas_bsec_falls_back_to_scan},
#endif
    {"gas_scan_profile", test_gas_scan_profile},
    {"serializer_csv", test_serializer_csv},
    {"serializer_gas_columns", test_serializer_gas_columns},
    {"serializer_json", test_serializer_json},
    {"serializer_errors", test_serializer_errors},
    {"protocol_crc_and_telemetry", test_protocol_crc_and_telemetry},
    {"protocol_commands_and_ack", test_protocol_commands_and_ack},
    {"tx_queue", test_tx_queue},
    {"event_queue", test_event_queue},
    {"init_failure_logging", test_init_failure_logging},
    {"csv_log_buffering", test_csv_log_buffering},
    {"csv_log_recovery_layout", test_csv_log_recovery_layout},
    {"csv_log_error_paths", test_csv_log_error_paths},
    {"gnss_freshness", test_gnss_freshness},
    {"radio_init_send_and_errors", test_radio_init_send_and_errors},
    {"radio_check_config", test_radio_check_config},
    {"radio_settings_and_receive", test_radio_settings_and_receive},
    {"frame_capture_and_gnss", test_frame_capture_and_gnss},
    {"hardware_sensor_checks", test_hardware_sensor_checks},
    {"hardware_sd_radio_servo", test_hardware_sd_radio_servo},
    {"servo_motion_api", test_servo_motion_api},
    {"usb_cdc_enumerates_and_moves_bytes", test_usb_cdc_enumerates_and_moves_bytes},
    {"link_sends_same_packet_over_radio_and_usb", test_link_sends_same_packet_over_radio_and_usb},
    {"actuator_safe_arming", test_actuator_safe_arming},
    {"app_init_and_diagnostics", test_app_init_and_diagnostics},
    {"app_actions_and_runtime_failures", test_app_actions_and_runtime_failures},
    {"app_gas_sampling_follows_state", test_app_gas_sampling_follows_state},
    {"app_protocol_commands", test_app_protocol_commands},
};

int main(void)
{
  int failures = 0;
  size_t count = sizeof(tests) / sizeof(tests[0]);

  for (size_t i = 0U; i < count; i++)
  {
    fake_hal_reset();
    fake_devices_reset();
#if CANSAT_BSEC_AVAILABLE
    fake_bsec_reset();
#endif
    int result = tests[i].function();
    if (result == 0)
    {
      printf("PASS %s\n", tests[i].name);
    }
    else
    {
      printf("FAIL %s\n", tests[i].name);
      failures++;
    }
  }

  printf("%zu tests, %d failures\n", count, failures);
  return (failures == 0) ? 0 : 1;
}
