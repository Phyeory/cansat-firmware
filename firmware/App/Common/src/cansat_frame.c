#include "cansat_frame.h"

#include "stm32g4xx_hal.h"

#include "cansat_state.h"

#include <stddef.h>

void cansat_frame_capture(cansat_frame_t *frame,
                          cansat_devices_t *devices,
                          cansat_state_machine_t *state)
{
  if ((frame == NULL) || (devices == NULL) || (state == NULL))
  {
    return;
  }

  frame->t_ms = HAL_GetTick();
  frame->valid_mask = 0U;

  lsm6dsv_data_t imu;
  if (lsm6dsv_read(&devices->lsm6dsv, &imu) == 1)
  {
    frame->imu = imu;
    frame->valid_mask |= (uint8_t)CANSAT_FRAME_LSM6DSV_VALID;
  }

  mlx90395_data_t mag;
  if (mlx90395_read(&devices->mlx90395, &mag) == 1)
  {
    frame->mag = mag;
    frame->valid_mask |= (uint8_t)CANSAT_FRAME_MLX90395_VALID;
  }

  if (state->state != CANSAT_STATE_ASCENT)
  {
    bmp581_data_t bmp;
    if (bmp581_read(&devices->bmp581, &bmp) == 1)
    {
      frame->bmp581 = bmp;
      frame->valid_mask |= (uint8_t)CANSAT_FRAME_BMP581_VALID;
    }

    sht45_data_t sht;
    if (sht45_read(&devices->sht45, &sht) == 1)
    {
      frame->sht45 = sht;
      frame->valid_mask |= (uint8_t)CANSAT_FRAME_SHT45_VALID;
    }
  }

  /* One gas heater step per row at most; the rest stay queued for later rows. */
  cansat_gas_sample_t gas;
  if (cansat_gas_take_sample(&devices->gas, &gas) == 1U)
  {
    frame->bme688 = gas.sample;
    frame->gas_heater_temp_c = gas.heater_temp_c;
    frame->valid_mask |= (uint8_t)CANSAT_FRAME_BME688_VALID;
  }
  if (cansat_gas_take_output(&devices->gas, &frame->bsec) == 1U)
  {
    frame->valid_mask |= (uint8_t)CANSAT_FRAME_BSEC_VALID;
  }

  uint32_t now_ms = HAL_GetTick();
  (void)max_m10s_poll(&devices->gnss);
  if ((devices->gnss.fix != 0U) &&
      (max_m10s_is_fresh(&devices->gnss, now_ms, MAX_M10S_FIX_TIMEOUT_MS) != 0U))
  {
    frame->lat_deg = devices->gnss.lat_deg;
    frame->lon_deg = devices->gnss.lon_deg;
    frame->gps_alt_m = devices->gnss.alt_m;
    frame->sats = devices->gnss.sats;
    frame->valid_mask |= (uint8_t)CANSAT_FRAME_GNSS_VALID;
  }
}
