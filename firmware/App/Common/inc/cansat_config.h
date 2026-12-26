#pragma once

#define CANSAT_SAMPLE_PERIOD_MS          100U
#define CANSAT_TELEMETRY_PERIOD_MS       1000U
#define CANSAT_SD_BLOCK_SIZE             512U
#define CANSAT_SD_EVENT_LOG_START_LBA    2048U
#define CANSAT_SD_CSV_START_LBA          4096U
#define CANSAT_CSV_ROW_MAX_SIZE          512U
#define CANSAT_EVENT_QUEUE_SIZE          16U
#define CANSAT_TX_QUEUE_SIZE             4U
#define CANSAT_TX_PACKET_SIZE            255U
/* 0 = run gas sampling (BME688 heater scan and BSEC) only outside ASCENT,
 * 1 = run it in every flight state as well, which warms the gas element up on
 * the pad before launch. */
#define CANSAT_GAS_ALWAYS_ON             0U
