#pragma once

#include "cansat_frame.h"

#include <stdint.h>

int cansat_frame_to_csv(const cansat_frame_t *frame,
                        char *out,
                        uint16_t out_size);
int cansat_frame_to_json(const cansat_frame_t *frame,
                         uint32_t seq,
                         char *out,
                         uint16_t out_size);
