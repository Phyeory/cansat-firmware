#include "cansat_ground_cal.h"

#include "stm32g4xx_hal.h"

#include <stddef.h>
#include <string.h>

int cansat_calibrate_ground(cansat_devices_t *devices,
                            cansat_ground_reference_t *reference)
{
  if ((devices == NULL) || (reference == NULL))
  {
    return -1;
  }

  memset(reference, 0, sizeof(*reference));

  float bmp_pressure_sum = 0.0f;
  float bmp_temp_sum = 0.0f;
  uint8_t bmp_count = 0U;

  HAL_Delay(50U);
  for (uint8_t i = 0U; i < CANSAT_GROUND_BMP_SAMPLES; i++)
  {
    bmp581_data_t bmp;
    if ((bmp581_read(&devices->bmp581, &bmp) == 0) &&
        (bmp.pressure_hpa > 100.0f) && (bmp.pressure_hpa < 1200.0f))
    {
      bmp_pressure_sum += bmp.pressure_hpa;
      bmp_temp_sum += bmp.temp_c;
      bmp_count++;
    }
    HAL_Delay(20U);
  }

  float bme_pressure_sum = 0.0f;
  float bme_temp_sum = 0.0f;
  float bme_rh_sum = 0.0f;
  float gas_sum = 0.0f;
  uint8_t bme_count = 0U;

  for (uint8_t i = 0U; i < CANSAT_GROUND_BME_SAMPLES; i++)
  {
    bme688_data_t bme;
    if (bme688_start(&devices->bme688) == 0)
    {
      HAL_Delay(200U);
      if ((bme688_read(&devices->bme688, &bme) == 1) &&
          (bme.pressure_hpa > 100.0f) && (bme.pressure_hpa < 1200.0f))
      {
        bme_pressure_sum += bme.pressure_hpa;
        bme_temp_sum += bme.temp_c;
        bme_rh_sum += bme.rh_pct;
        gas_sum += bme.gas_resistance_ohm;
        bme_count++;
      }
    }
  }

  float sht_temp_sum = 0.0f;
  float sht_rh_sum = 0.0f;
  uint8_t sht_count = 0U;

  for (uint8_t i = 0U; i < CANSAT_GROUND_SHT_SAMPLES; i++)
  {
    sht45_data_t sht;
    if (sht45_start(&devices->sht45) == 0)
    {
      HAL_Delay(20U);
      if (sht45_read(&devices->sht45, &sht) == 0)
      {
        sht_temp_sum += sht.temp_c;
        sht_rh_sum += sht.rh_pct;
        sht_count++;
      }
    }
  }

  if (bmp_count > 0U)
  {
    reference->bmp_pressure_hpa = bmp_pressure_sum / (float)bmp_count;
    reference->pressure_hpa = reference->bmp_pressure_hpa;
    reference->pressure_valid = 1U;
    reference->temperature_c = bmp_temp_sum / (float)bmp_count;
  }

  if (bme_count > 0U)
  {
    reference->bme_pressure_hpa = bme_pressure_sum / (float)bme_count;
    reference->gas_resistance_ohm = gas_sum / (float)bme_count;
    reference->gas_valid = 1U;
    if (reference->pressure_valid == 0U)
    {
      reference->pressure_hpa = reference->bme_pressure_hpa;
      reference->pressure_valid = 1U;
    }
    if (bmp_count == 0U)
    {
      reference->temperature_c = bme_temp_sum / (float)bme_count;
    }
    reference->humidity_pct = bme_rh_sum / (float)bme_count;
  }

  if (sht_count > 0U)
  {
    float sht_temp = sht_temp_sum / (float)sht_count;
    float sht_rh = sht_rh_sum / (float)sht_count;
    reference->temperature_c = sht_temp;
    reference->humidity_pct = sht_rh;
  }

  float gnss_alt_sum = 0.0f;
  uint8_t gnss_count = 0U;
  uint32_t gnss_start_ms = HAL_GetTick();

  while (((HAL_GetTick() - gnss_start_ms) < CANSAT_GROUND_GNSS_TIMEOUT_MS) &&
         (gnss_count < CANSAT_GROUND_GNSS_SAMPLES))
  {
    (void)max_m10s_poll(&devices->gnss);
    if (devices->gnss.fix != 0U)
    {
      gnss_alt_sum += devices->gnss.alt_m;
      gnss_count++;
    }
    HAL_Delay(100U);
  }

  if (gnss_count > 0U)
  {
    reference->altitude_m = gnss_alt_sum / (float)gnss_count;
    reference->altitude_valid = 1U;
  }

  return (reference->pressure_valid != 0U) ? 0 : -2;
}
