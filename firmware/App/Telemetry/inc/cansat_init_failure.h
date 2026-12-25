#pragma once

#include "cansat_devices.h"
#include "cansat_event_log.h"
#include "cansat_event_queue.h"

#include <stdint.h>

int cansat_log_init_failure(cansat_telemetry_queue_t *queue,
                            cansat_sd_log_t *log,
                            cansat_device_id_t device,
                            uint8_t status);
int cansat_log_runtime_failure(cansat_telemetry_queue_t *queue,
                               cansat_sd_log_t *log,
                               cansat_device_id_t device,
                               uint8_t status);
int cansat_log_sd_event(cansat_sd_log_t *log,
                        uint8_t type,
                        cansat_device_id_t device,
                        uint8_t status);
void cansat_log_device_init_failures(const cansat_devices_status_t *status,
                                     cansat_telemetry_queue_t *queue,
                                     cansat_sd_log_t *log);
