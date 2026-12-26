#pragma once

#include "cansat_event_queue.h"
#include "cansat_frame.h"

#include <stdint.h>

/* Gas-class columns exist only when the BSEC gas-scan solution is built in;
 * they are never filled by the air-quality solution. */
#if (CANSAT_BSEC_AVAILABLE != 0) && (CANSAT_GAS_BSEC_SOLUTION == 2U)
#define CANSAT_CSV_HAS_GAS_CLASSES 1
#define CANSAT_CSV_GAS_CLASS_COLUMNS \
    ",bsec_gas_estimate_1,bsec_gas_estimate_2,bsec_gas_estimate_3," \
    "bsec_gas_estimate_4,bsec_gas_estimate_accuracy"
#else
#define CANSAT_CSV_HAS_GAS_CLASSES 0
#define CANSAT_CSV_GAS_CLASS_COLUMNS ""
#endif

/* Canonical flight CSV header. The column order must match cansat_frame_to_csv(). */
#define CANSAT_CSV_HEADER \
    "t_ms,seq,temp_c,pressure_hpa,bme_temp_c,bme_pressure_hpa,rh_pct," \
    "gas_resistance_ohm,sht_temp_c,sht_rh_pct,acc_x,acc_y,acc_z,gyr_x," \
    "gyr_y,gyr_z,lat,lon,gps_alt_m,sats,mag_x,mag_y,mag_z," \
    "gas_heater_step,gas_heater_temp_c," \
    "bsec_iaq,bsec_iaq_accuracy,bsec_static_iaq,bsec_co2_equivalent_ppm," \
    "bsec_bvoc_equivalent_ppm,bsec_gas_percentage,bsec_comp_gas_ohm," \
    "bsec_stabilized,bsec_run_in" CANSAT_CSV_GAS_CLASS_COLUMNS "\n"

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
