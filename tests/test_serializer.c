#include "test_support.h"
#include "tests.h"

#include "cansat_config.h"
#include "cansat_telemetry_format.h"

#include <stdio.h>
#include <string.h>

static cansat_frame_t full_frame(void)
{
  cansat_frame_t frame;
  memset(&frame, 0, sizeof(frame));
  frame.t_ms = 12345U;
  frame.seq = 7U;
  frame.valid_mask = (uint8_t)(CANSAT_FRAME_BMP581_VALID |
                               CANSAT_FRAME_BME688_VALID |
                               CANSAT_FRAME_LSM6DSV_VALID |
                               CANSAT_FRAME_MLX90395_VALID |
                               CANSAT_FRAME_SHT45_VALID |
                               CANSAT_FRAME_GNSS_VALID);
  frame.bmp581.temp_c = 20.25f;
  frame.bmp581.pressure_hpa = 1013.5f;
  frame.bme688.temp_c = 21.5f;
  frame.bme688.pressure_hpa = 1012.25f;
  frame.bme688.rh_pct = 45.0f;
  frame.bme688.gas_resistance_ohm = 80000.0f;
  frame.bme688.gas_valid = 1U;
  frame.sht45.temp_c = 20.75f;
  frame.sht45.rh_pct = 46.25f;
  frame.imu.acc_x = 1.5f;
  frame.imu.acc_y = -2.25f;
  frame.imu.acc_z = 9.75f;
  frame.imu.gyr_x = 0.5f;
  frame.imu.gyr_y = -1.0f;
  frame.imu.gyr_z = 2.25f;
  frame.lat_deg = 51.5;
  frame.lon_deg = -1.25;
  frame.gps_alt_m = 112.5f;
  frame.sats = 9U;
  frame.mag.mag_x_uT = 20.5f;
  frame.mag.mag_y_uT = -10.0f;
  frame.mag.mag_z_uT = 40.25f;
  return frame;
}

/* One empty value per BSEC column; the gas-class columns exist only in the
 * firmware built with the BSEC gas-scan solution. */
#if CANSAT_CSV_HAS_GAS_CLASSES
#define CSV_EMPTY_BSEC_COLUMNS ",,,,,,,,,,,,,,"
#else
#define CSV_EMPTY_BSEC_COLUMNS ",,,,,,,,,"
#endif

/* Number of columns named in the CSV header. */
static uint16_t header_columns(void)
{
  uint16_t columns = 1U;

  for (const char *p = CANSAT_CSV_HEADER; *p != '\n'; p++)
  {
    if (*p == ',')
    {
      columns++;
    }
  }
  return columns;
}

int test_serializer_csv(void)
{
  cansat_frame_t frame = full_frame();
  char out[CANSAT_CSV_ROW_MAX_SIZE];
  uint16_t written = 123U;
  const char expected[] =
      "12345,7,20.25,1013.50,21.50,1012.25,45.00,80000.0,20.75,46.25,"
      "1.500,-2.250,9.750,0.500,-1.000,2.250,51.50000,-1.25000,112.50,9,"
      "20.50,-10.00,40.25,0,0" CSV_EMPTY_BSEC_COLUMNS "\n";

  TEST_ASSERT(cansat_frame_to_csv(&frame, out, (uint16_t)sizeof(out),
                                  &written) == 0);
  TEST_ASSERT(written == (uint16_t)(sizeof(expected) - 1U));
  TEST_ASSERT(strcmp(out, expected) == 0);

  cansat_frame_t empty;
  memset(&empty, 0, sizeof(empty));
  TEST_ASSERT(cansat_frame_to_csv(&empty, out, (uint16_t)sizeof(out),
                                  &written) == 0);
  /* One row always has a value or an empty field for every header column. */
  /* Two values, one comma per further column, one newline. */
  TEST_ASSERT(written == (uint16_t)(header_columns() + 2U));
  TEST_ASSERT(out[0] == '0');
  TEST_ASSERT(out[1] == ',');
  TEST_ASSERT(out[2] == '0');
  for (uint16_t i = 3U; i < (uint16_t)(written - 1U); i++)
  {
    TEST_ASSERT(out[i] == ',');
  }
  TEST_ASSERT(out[written - 1U] == '\n');
  TEST_ASSERT(out[written] == '\0');

  cansat_frame_t only_bme = full_frame();
  only_bme.t_ms = 0U;
  only_bme.seq = 0U;
  only_bme.valid_mask = CANSAT_FRAME_BME688_VALID;
  only_bme.bmp581.temp_c = 999.0f;
  only_bme.sht45.temp_c = 999.0f;
  only_bme.imu.acc_x = 999.0f;
  only_bme.mag.mag_x_uT = 999.0f;
  only_bme.lat_deg = 999.0;
  TEST_ASSERT(cansat_frame_to_csv(&only_bme, out, (uint16_t)sizeof(out),
                                  &written) == 0);
  TEST_ASSERT(strstr(out, "999") == NULL);
  TEST_ASSERT(strstr(out, ",,21.50,1012.25,45.00,80000.0,") != NULL);

  cansat_frame_t only_gnss = full_frame();
  only_gnss.t_ms = 0U;
  only_gnss.seq = 0U;
  only_gnss.valid_mask = CANSAT_FRAME_GNSS_VALID;
  only_gnss.lat_deg = 12.5;
  only_gnss.lon_deg = 34.5;
  only_gnss.gps_alt_m = 100.0f;
  only_gnss.sats = 11U;
  TEST_ASSERT(cansat_frame_to_csv(&only_gnss, out, (uint16_t)sizeof(out),
                                  &written) == 0);
  TEST_ASSERT(strstr(out, ",12.50000,34.50000,100.00,11,") != NULL);
  return 0;
}

/* The heater scan and BSEC columns: which heater step produced the reading,
 * its temperature, and the BSEC outputs produced with it. */
int test_serializer_gas_columns(void)
{
  cansat_frame_t frame = full_frame();
  char out[CANSAT_CSV_ROW_MAX_SIZE];
  char tail[112];
  uint16_t written = 123U;
#if CANSAT_CSV_HAS_GAS_CLASSES
  const char classes[] = ",0.100,0.200,0.300,0.400,3";
  const char no_classes[] = ",,,,,";
#else
  const char classes[] = "";
  const char no_classes[] = "";
#endif

  frame.valid_mask = (uint8_t)(CANSAT_FRAME_BME688_VALID | CANSAT_FRAME_BSEC_VALID);
  frame.bme688.heater_step = 3U;
  frame.gas_heater_temp_c = 100U;
  frame.bsec.valid_mask = (uint16_t)(CANSAT_BSEC_VALID_IAQ | CANSAT_BSEC_VALID_STATIC_IAQ |
                                     CANSAT_BSEC_VALID_CO2 | CANSAT_BSEC_VALID_VOC |
                                     CANSAT_BSEC_VALID_GAS_PERCENTAGE |
                                     CANSAT_BSEC_VALID_COMP_GAS |
                                     CANSAT_BSEC_VALID_STABILIZED |
                                     CANSAT_BSEC_VALID_RUN_IN |
                                     CANSAT_BSEC_VALID_GAS_ESTIMATE |
                                     CANSAT_BSEC_VALID_GAS_EST_ACC);
  frame.bsec.iaq = 25.0f;
  frame.bsec.iaq_accuracy = 2U;
  frame.bsec.static_iaq = 100.5f;
  frame.bsec.co2_equivalent_ppm = 400.0f;
  frame.bsec.breath_voc_equivalent_ppm = 0.5f;
  frame.bsec.gas_percentage = 50.0f;
  frame.bsec.compensated_gas_ohm = 60000.0f;
  frame.bsec.stabilization_status = 1U;
  frame.bsec.gas_estimate[0] = 0.1f;
  frame.bsec.gas_estimate[1] = 0.2f;
  frame.bsec.gas_estimate[2] = 0.3f;
  frame.bsec.gas_estimate[3] = 0.4f;
  frame.bsec.gas_estimate_accuracy = 3U;

  TEST_ASSERT(cansat_frame_to_csv(&frame, out, (uint16_t)sizeof(out), &written) == 0);
  TEST_ASSERT(written == (uint16_t)strlen(out));
  snprintf(tail, sizeof(tail),
           ",100,25.00,2,100.50,400.0,0.500,50.0,60000.0,1,0%s\n", classes);
  TEST_ASSERT(strlen(out) > strlen(tail));
  TEST_ASSERT(strcmp(&out[strlen(out) - strlen(tail)], tail) == 0);

  /* Each BSEC field is written only when it was produced. */
  frame.bsec.valid_mask = (uint16_t)(CANSAT_BSEC_VALID_IAQ | CANSAT_BSEC_VALID_CO2);
  TEST_ASSERT(cansat_frame_to_csv(&frame, out, (uint16_t)sizeof(out), &written) == 0);
  snprintf(tail, sizeof(tail), ",3,100,25.00,2,,400.0,,,,,%s\n", no_classes);
  TEST_ASSERT(strcmp(&out[strlen(out) - strlen(tail)], tail) == 0);

  /* An invalid gas reading leaves the gas resistance empty; the step is still logged. */
  frame.bme688.gas_valid = 0U;
  TEST_ASSERT(cansat_frame_to_csv(&frame, out, (uint16_t)sizeof(out), &written) == 0);
  TEST_ASSERT(strstr(out, ",7,,,21.50,1012.25,45.00,,,") != NULL);
  TEST_ASSERT(strstr(out, "80000.0") == NULL);
  TEST_ASSERT(strstr(out, ",,3,100,25.00,2,,400.0,") != NULL);

  /* BSEC values are not sent over the radio, where space is tight. */
  TEST_ASSERT(cansat_frame_to_json(&frame, 1U, out, (uint16_t)sizeof(out), &written) == 0);
  TEST_ASSERT(strstr(out, "\"bme_temp_c\":21.50,\"bme_pressure_hpa\":1012.25,\"rh_pct\":45.00}") != NULL);
  TEST_ASSERT(strstr(out, "gas_resistance_ohm") == NULL);
  TEST_ASSERT(strstr(out, "bsec") == NULL);
  TEST_ASSERT(strstr(out, "heater") == NULL);
  return 0;
}

int test_serializer_json(void)
{
  cansat_frame_t frame = full_frame();
  char out[512];
  uint16_t written = 123U;
  const char expected[] =
      "{\"t_ms\":12345,\"seq\":7,\"temp_c\":20.25,\"pressure_hpa\":1013.50,"
      "\"bme_temp_c\":21.50,\"bme_pressure_hpa\":1012.25,\"rh_pct\":45.00,"
      "\"gas_resistance_ohm\":80000.0,\"sht_temp_c\":20.75,"
      "\"sht_rh_pct\":46.25,\"acc_x\":1.5,\"acc_y\":-2.3,\"acc_z\":9.8,"
      "\"gyr_x\":0.5,\"gyr_y\":-1.0,\"gyr_z\":2.3,\"lat\":51.50000,"
      "\"lon\":-1.25000,\"gps_alt_m\":112.5,\"sats\":9}";

  TEST_ASSERT(cansat_frame_to_json(&frame, 7U, out, (uint16_t)sizeof(out),
                                   &written) == 0);
  TEST_ASSERT(written == (uint16_t)(sizeof(expected) - 1U));
  TEST_ASSERT(strcmp(out, expected) == 0);

  cansat_frame_t bmp_only;
  memset(&bmp_only, 0, sizeof(bmp_only));
  bmp_only.valid_mask = CANSAT_FRAME_BMP581_VALID;
  bmp_only.bmp581.temp_c = 20.25f;
  bmp_only.bmp581.pressure_hpa = 1013.5f;
  const char bmp_expected[] =
      "{\"t_ms\":0,\"seq\":99,\"temp_c\":20.25,\"pressure_hpa\":1013.50}";
  TEST_ASSERT(cansat_frame_to_json(&bmp_only, 99U, out,
                                   (uint16_t)sizeof(out), &written) == 0);
  TEST_ASSERT(strcmp(out, bmp_expected) == 0);

  cansat_frame_t gnss_only;
  memset(&gnss_only, 0, sizeof(gnss_only));
  gnss_only.t_ms = 5U;
  gnss_only.valid_mask = CANSAT_FRAME_GNSS_VALID;
  gnss_only.lat_deg = 1.5;
  gnss_only.lon_deg = -2.25;
  gnss_only.gps_alt_m = 3.5f;
  gnss_only.sats = 7U;

  char full[512];
  uint16_t full_len = 0U;
  TEST_ASSERT(cansat_frame_to_json(&gnss_only, 1U, full,
                                   (uint16_t)sizeof(full), &full_len) == 0);
  const char full_expected[] =
      "{\"t_ms\":5,\"seq\":1,\"lat\":1.50000,\"lon\":-2.25000,"
      "\"gps_alt_m\":3.5,\"sats\":7}";
  TEST_ASSERT(strcmp(full, full_expected) == 0);
  TEST_ASSERT(full_len == (uint16_t)(sizeof(full_expected) - 1U));

  const char no_sats_expected[] =
      "{\"t_ms\":5,\"seq\":1,\"lat\":1.50000,\"lon\":-2.25000,"
      "\"gps_alt_m\":3.5}";
  uint16_t no_sats_len = (uint16_t)(sizeof(no_sats_expected) - 1U);
  TEST_ASSERT(no_sats_len + 9U == full_len);
  char fallback[512];
  TEST_ASSERT(cansat_frame_to_json(&gnss_only, 1U, fallback,
                                   (uint16_t)(no_sats_len + 1U),
                                   &written) == 0);
  TEST_ASSERT(written == no_sats_len);
  TEST_ASSERT(strcmp(fallback, no_sats_expected) == 0);

  cansat_frame_t empty;
  memset(&empty, 0, sizeof(empty));
  TEST_ASSERT(cansat_frame_to_json(&empty, 3U, out, (uint16_t)sizeof(out),
                                   &written) == 0);
  TEST_ASSERT(strcmp(out, "{\"t_ms\":0,\"seq\":3}") == 0);
  return 0;
}

int test_serializer_errors(void)
{
  cansat_frame_t frame = full_frame();
  char out[16];
  uint16_t written = 99U;

  TEST_ASSERT(cansat_frame_to_csv(NULL, out, (uint16_t)sizeof(out),
                                  &written) == -1);
  TEST_ASSERT(cansat_frame_to_csv(&frame, NULL, (uint16_t)sizeof(out),
                                  &written) == -1);
  TEST_ASSERT(cansat_frame_to_csv(&frame, out, 0U, &written) == -1);
  TEST_ASSERT(cansat_frame_to_csv(&frame, out, (uint16_t)sizeof(out),
                                  NULL) == -1);
  written = 99U;
  TEST_ASSERT(cansat_frame_to_csv(&frame, out, (uint16_t)sizeof(out),
                                  &written) == -1);
  TEST_ASSERT(written == 0U);

  TEST_ASSERT(cansat_frame_to_json(NULL, 1U, out, (uint16_t)sizeof(out),
                                   &written) == -1);
  TEST_ASSERT(cansat_frame_to_json(&frame, 1U, NULL,
                                   (uint16_t)sizeof(out), &written) == -1);
  TEST_ASSERT(cansat_frame_to_json(&frame, 1U, out, 0U, &written) == -1);
  TEST_ASSERT(cansat_frame_to_json(&frame, 1U, out, (uint16_t)sizeof(out),
                                   NULL) == -1);
  written = 99U;
  TEST_ASSERT(cansat_frame_to_json(&frame, 1U, out, (uint16_t)sizeof(out),
                                   &written) == -1);
  TEST_ASSERT(written == 0U);
  return 0;
}
