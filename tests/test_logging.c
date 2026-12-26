#include "test_support.h"
#include "tests.h"

#include "cansat_csv_log.h"
#include "cansat_telemetry_format.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static cansat_frame_t sample_frame(uint32_t index)
{
  cansat_frame_t frame;
  memset(&frame, 0, sizeof(frame));
  frame.t_ms = 1000U + index * 100U;
  frame.seq = index;
  frame.valid_mask = (uint8_t)(CANSAT_FRAME_BMP581_VALID |
                               CANSAT_FRAME_BME688_VALID |
                               CANSAT_FRAME_LSM6DSV_VALID |
                               CANSAT_FRAME_MLX90395_VALID |
                               CANSAT_FRAME_SHT45_VALID |
                               CANSAT_FRAME_GNSS_VALID);
  frame.bmp581.temp_c = 20.25f;
  frame.bmp581.pressure_hpa = 1013.25f;
  frame.bme688.temp_c = 21.5f;
  frame.bme688.pressure_hpa = 1012.25f;
  frame.bme688.rh_pct = 45.0f;
  frame.bme688.gas_resistance_ohm = 80000.0f;
  frame.bme688.gas_valid = 1U;
  frame.bme688.heater_step = 4U;
  frame.gas_heater_temp_c = 200U;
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

int test_csv_log_buffering(void)
{
  cansat_csv_log_t log;
  sdcard_t sd;
  memset(&sd, 0, sizeof(sd));

  cansat_csv_log_init(NULL, &sd, 1U);
  cansat_csv_log_init(&log, &sd, 1U);
  TEST_ASSERT(log.next_lba == CANSAT_SD_CSV_START_LBA);
  TEST_ASSERT(log.used == 0U);
  TEST_ASSERT(log.header_written == 0U);

  for (uint16_t i = 0U; i < 10U; i++)
  {
    TEST_ASSERT(cansat_csv_log_append_row(&log, "a\n", 2U) == 0);
  }
  TEST_ASSERT(log.header_written == 1U);
  TEST_ASSERT(fake_sd_write_count == 0U);
  TEST_ASSERT(cansat_csv_log_flush(&log) == 0);
  TEST_ASSERT(fake_sd_write_count == 1U);
  TEST_ASSERT(log.next_lba == CANSAT_SD_CSV_START_LBA + 1U);
  TEST_ASSERT(log.used == 0U);
  TEST_ASSERT(cansat_csv_log_flush(&log) == 0);
  TEST_ASSERT(fake_sd_write_count == 1U);

  uint8_t *block = fake_sd_memory[CANSAT_SD_CSV_START_LBA];
  TEST_ASSERT(memcmp(block, "t_ms,seq,", 9U) == 0);
  char block_text[CANSAT_SD_BLOCK_SIZE + 1U];
  memcpy(block_text, block, CANSAT_SD_BLOCK_SIZE);
  block_text[CANSAT_SD_BLOCK_SIZE] = '\0';
  TEST_ASSERT(strstr(block_text, "a\na\na\na\na\na\na\na\na\na\n") !=
              NULL);
  TEST_ASSERT(block[511] == '\n');

  fake_devices_reset();
  cansat_csv_log_init(&log, &sd, 1U);
  char big[CANSAT_SD_BLOCK_SIZE];
  memset(big, 'Z', sizeof(big));
  TEST_ASSERT(cansat_csv_log_append_row(&log, big,
                                        (uint16_t)sizeof(big)) == 0);
  TEST_ASSERT(fake_sd_write_count == 1U);
  TEST_ASSERT(log.used == CANSAT_SD_BLOCK_SIZE);
  TEST_ASSERT(log.next_lba == CANSAT_SD_CSV_START_LBA + 1U);
  TEST_ASSERT(cansat_csv_log_append_row(&log, "x", 1U) == 0);
  TEST_ASSERT(fake_sd_write_count == 2U);
  TEST_ASSERT(log.used == 1U);
  TEST_ASSERT(log.next_lba == CANSAT_SD_CSV_START_LBA + 2U);
  TEST_ASSERT(fake_sd_memory[CANSAT_SD_CSV_START_LBA + 1U][0] == 'Z');
  TEST_ASSERT(fake_sd_memory[CANSAT_SD_CSV_START_LBA + 1U][511] == 'Z');

  TEST_ASSERT(cansat_csv_log_flush(&log) == 0);
  TEST_ASSERT(fake_sd_write_count == 3U);
  block = fake_sd_memory[CANSAT_SD_CSV_START_LBA + 2U];
  TEST_ASSERT(block[0] == 'x');
  TEST_ASSERT(block[1] == '\n');
  for (uint16_t i = 2U; i < CANSAT_SD_BLOCK_SIZE; i++)
  {
    TEST_ASSERT(block[i] == '\n');
  }
  return 0;
}

int test_csv_log_recovery_layout(void)
{
  cansat_csv_log_t log;
  sdcard_t sd;
  memset(&sd, 0, sizeof(sd));
  cansat_csv_log_init(&log, &sd, 1U);

  enum { FRAME_COUNT = 8 };
  char expected[FRAME_COUNT][CANSAT_CSV_ROW_MAX_SIZE];
  uint16_t expected_len[FRAME_COUNT];

  for (uint32_t i = 0U; i < FRAME_COUNT; i++)
  {
    cansat_frame_t frame = sample_frame(i);
    TEST_ASSERT(cansat_log_frame_csv(&log, &frame) == 0);
    /* Rows are buffered: at most one sector is written per row. */
    TEST_ASSERT(fake_sd_write_count <= (uint32_t)(i + 1U));
    TEST_ASSERT(cansat_frame_to_csv(&frame, expected[i],
                                    (uint16_t)sizeof(expected[i]),
                                    &expected_len[i]) == 0);
  }
  TEST_ASSERT(cansat_csv_log_flush(&log) == 0);

  uint32_t blocks = log.next_lba - CANSAT_SD_CSV_START_LBA;
  TEST_ASSERT(blocks >= 1U);
  TEST_ASSERT(blocks <= FRAME_COUNT);
  TEST_ASSERT(fake_sd_write_count == blocks);
  TEST_ASSERT(log.used == 0U);

  char stream[FRAME_COUNT * CANSAT_SD_BLOCK_SIZE + 1U];
  size_t stream_len = 0U;
  for (uint32_t i = 0U; i < blocks; i++)
  {
    memcpy(&stream[stream_len],
           fake_sd_memory[CANSAT_SD_CSV_START_LBA + i],
           CANSAT_SD_BLOCK_SIZE);
    stream_len += CANSAT_SD_BLOCK_SIZE;
  }
  stream[stream_len] = '\0';

  char *line = strtok(stream, "\n");
  TEST_ASSERT(line != NULL);
  TEST_ASSERT(strlen(line) == sizeof(CANSAT_CSV_HEADER) - 2U);
  TEST_ASSERT(strncmp(line, CANSAT_CSV_HEADER, sizeof(CANSAT_CSV_HEADER) - 2U) == 0);
  for (uint32_t i = 0U; i < FRAME_COUNT; i++)
  {
    line = strtok(NULL, "\n");
    TEST_ASSERT(line != NULL);
    TEST_ASSERT(expected_len[i] >= 1U);
    expected[i][expected_len[i] - 1U] = '\0';
    TEST_ASSERT(strcmp(line, expected[i]) == 0);
  }
  TEST_ASSERT(strtok(NULL, "\n") == NULL);

  const char *image_path = getenv("CANSAT_TEST_SD_IMAGE");
  if (image_path != NULL)
  {
    FILE *image = fopen(image_path, "wb");
    TEST_ASSERT(image != NULL);
    TEST_ASSERT(fseek(image,
                      (long)(CANSAT_SD_CSV_START_LBA * CANSAT_SD_BLOCK_SIZE),
                      SEEK_SET) == 0);
    for (uint32_t i = 0U; i < blocks; i++)
    {
      size_t written = fwrite(fake_sd_memory[CANSAT_SD_CSV_START_LBA + i],
                              1U, CANSAT_SD_BLOCK_SIZE, image);
      TEST_ASSERT(written == CANSAT_SD_BLOCK_SIZE);
    }
    TEST_ASSERT(fclose(image) == 0);
  }
  return 0;
}

int test_csv_log_error_paths(void)
{
  cansat_csv_log_t log;
  sdcard_t sd;
  memset(&sd, 0, sizeof(sd));

  cansat_csv_log_init(NULL, &sd, 1U);
  cansat_csv_log_init(&log, &sd, 0U);
  TEST_ASSERT(cansat_csv_log_append_row(&log, "x\n", 2U) == -1);
  TEST_ASSERT(cansat_csv_log_flush(&log) == -1);
  TEST_ASSERT(cansat_csv_log_append_row(NULL, "x\n", 2U) == -1);
  TEST_ASSERT(cansat_csv_log_flush(NULL) == -1);

  cansat_csv_log_init(&log, &sd, 1U);
  TEST_ASSERT(cansat_csv_log_append_row(&log, NULL, 2U) == -1);
  TEST_ASSERT(cansat_csv_log_append_row(&log, "x\n", 0U) == -1);
  TEST_ASSERT(cansat_csv_log_flush(&log) == 0);

  cansat_csv_log_init(&log, NULL, 1U);
  TEST_ASSERT(cansat_csv_log_append_row(&log, "x\n", 2U) == 0);
  TEST_ASSERT(cansat_csv_log_flush(&log) == -1);

  cansat_csv_log_init(&log, &sd, 1U);
  TEST_ASSERT(cansat_csv_log_append_row(&log, "hello\n", 6U) == 0);
  fake_sd_write_result = -1;
  TEST_ASSERT(cansat_csv_log_flush(&log) == -1);
  TEST_ASSERT(log.next_lba == CANSAT_SD_CSV_START_LBA);
  uint32_t used_before = log.used;
  TEST_ASSERT(used_before > 0U);
  fake_sd_write_result = 0;
  TEST_ASSERT(cansat_csv_log_flush(&log) == 0);
  TEST_ASSERT(log.next_lba == CANSAT_SD_CSV_START_LBA + 1U);
  TEST_ASSERT(log.used == 0U);

  fake_devices_reset();
  cansat_csv_log_init(&log, &sd, 1U);
  char oversized[CANSAT_SD_BLOCK_SIZE + 1U];
  memset(oversized, 'q', sizeof(oversized));
  TEST_ASSERT(cansat_csv_log_append_row(&log, oversized,
                                        (uint16_t)sizeof(oversized)) == -1);

  fake_devices_reset();
  cansat_csv_log_init(&log, &sd, 1U);
  cansat_frame_t frame = sample_frame(0U);
  TEST_ASSERT(cansat_log_frame_csv(NULL, &frame) == -1);
  TEST_ASSERT(cansat_log_frame_csv(&log, NULL) == -1);
  cansat_csv_log_init(&log, &sd, 0U);
  TEST_ASSERT(cansat_log_frame_csv(&log, &frame) == -1);
  cansat_csv_log_init(&log, &sd, 1U);
  TEST_ASSERT(cansat_log_frame_csv(&log, &frame) == 0);
  /* The header takes most of the first sector, so that sector is written at
   * once and the row waits in the next one. */
  TEST_ASSERT(fake_sd_write_count == 1U);
  TEST_ASSERT(log.header_written == 1U);
  TEST_ASSERT(fake_sd_memory[CANSAT_SD_CSV_START_LBA][0] == 't');
  TEST_ASSERT(fake_sd_memory[CANSAT_SD_CSV_START_LBA][511] == '\n');
  return 0;
}
