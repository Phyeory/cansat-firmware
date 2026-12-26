#pragma once

#include "cansat_gas.h"

int test_state_init_and_transitions(void);
int test_state_error_paths(void);
int test_state_apogee_vote_tolerates_spikes(void);
int test_state_apogee_needs_sustained_drop(void);
int test_state_landing_holds_through_fix_dropouts(void);
int test_gas_scan_profile(void);
#if CANSAT_BSEC_AVAILABLE
int test_gas_bsec_air_quality(void);
int test_gas_bsec_falls_back_to_scan(void);
#endif
int test_serializer_csv(void);
int test_serializer_gas_columns(void);
int test_serializer_json(void);
int test_serializer_errors(void);
int test_tx_queue(void);
int test_event_queue(void);
int test_init_failure_logging(void);
int test_csv_log_buffering(void);
int test_csv_log_recovery_layout(void);
int test_csv_log_error_paths(void);
int test_gnss_freshness(void);
int test_radio_init_send_and_errors(void);
int test_radio_check_config(void);
int test_frame_capture_and_gnss(void);
int test_hardware_sensor_checks(void);
int test_hardware_sd_radio_servo(void);
int test_servo_motion_api(void);
int test_actuator_safe_arming(void);
int test_app_init_and_diagnostics(void);
int test_app_actions_and_runtime_failures(void);
int test_app_gas_sampling_follows_state(void);
