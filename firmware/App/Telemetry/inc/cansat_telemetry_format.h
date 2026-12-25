#pragma once

#include "cansat_event_queue.h"
#include "cansat_frame.h"

#include <stdint.h>

/* Formatters return 0 on success or -1 on failure; written receives the byte count. */
int cansat_frame_to_csv(const cansat_frame_t *frame,
                        char *out,
                        uint16_t out_size,
                        uint16_t *written);
int cansat_frame_to_json(const cansat_frame_t *frame,
                         uint32_t seq,
                         char *out,
                         uint16_t out_size,
                         uint16_t *written);
int cansat_telemetry_event_to_json(const cansat_telemetry_event_t *event,
                                   char *out,
                                   uint16_t out_size,
                                   uint16_t *written);
