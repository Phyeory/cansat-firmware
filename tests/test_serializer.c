#include "test_support.h"
#include "tests.h"

#include "cansat_config.h"
#include "cansat_telemetry_format.h"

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

int test_serializer_csv(void)
{
  cansat_frame_t frame = full_frame();
  char out[CANSAT_CSV_ROW_MAX_SIZE];
  uint16_t written = 123U;
  const char expected[] =
      "12345,7,20.25,1013.50,21.50,1012.25,45.00,80000.0,20.75,46.25,"
      "1.500,-2.250,9.750,0.500,-1.000,2.250,51.50000,-1.25000,112.50,9,"
      "20.50,-10.00,40.25\n";

  TEST_ASSERT(cansat_frame_to_csv(&frame, out, (uint16_t)sizeof(out),
                                  &written) == 0);
  TEST_ASSERT(written == (uint16_t)(sizeof(expected) - 1U));
  TEST_ASSERT(strcmp(out, expected) == 0);

  cansat_frame_t empty;
  memset(&empty, 0, sizeof(empty));
  TEST_ASSERT(cansat_frame_to_csv(&empty, out, (uint16_t)sizeof(out),
                                  &written) == 0);
  TEST_ASSERT(written == 25U);
  TEST_ASSERT(out[0] == '0');
  TEST_ASSERT(out[1] == ',');
  TEST_ASSERT(out[2] == '0');
  for (uint16_t i = 3U; i < 24U; i++)
  {
    TEST_ASSERT(out[i] == ',');
  }
  TEST_ASSERT(out[24] == '\n');
  TEST_ASSERT(out[25] == '\0');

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
