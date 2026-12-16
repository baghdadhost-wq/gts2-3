/*
 * Motion and environment sensors.
 *
 *   LSM6DSO  accelerometer + gyroscope (+ die temperature)   I2C1 0x6A (bus ASSUMED, board.h)
 *   LPS27HHW barometer + temperature                          I2C2 0x5C
 *   AK09918  magnetometer                                     I2C2 0x0C
 *
 * Register addresses, bit fields and scale factors come from the ST and AKM
 * datasheets (LSM6DSO DS12140, LPS27HHW DS13317, AK09918 datasheet).
 *
 * Power: every sensor stays in power-down until a client asks for data
 * (sensors_request). While at least one client is active the task samples
 * at 5 Hz; then the chips go back to power-down.
 */
#ifndef GTS2_OS_SENSORS_H
#define GTS2_OS_SENSORS_H

#include <stdint.h>

typedef struct {
    uint32_t seq;                 /* increments on every sample */
    int imu_ok, baro_ok, mag_ok;  /* last read succeeded and data was ready */
    int32_t accel_mg[3];          /* milli-g, +-4 g range */
    int32_t gyro_mdps[3];         /* milli-degrees per second, +-500 dps range */
    int32_t imu_temp_cdeg;        /* 0.01 degC */
    int32_t pressure_pa_x10;      /* 0.1 Pa (hPa * 1000) */
    int32_t baro_temp_cdeg;       /* 0.01 degC */
    int32_t mag_nt[3];            /* nanotesla */
    uint32_t errors;              /* bus errors since boot */
} sensor_data_t;

#define SENSOR_CLIENT_UI      (1u << 0)
#define SENSOR_CLIENT_CONSOLE (1u << 1)
#define SENSOR_CLIENT_APP     (1u << 2)

void sensors_init(void);
void sensors_task(void *arg);
void sensors_get(sensor_data_t *out);
/* Clients ask for sampling; sensors power down when no client is left. */
void sensors_request(uint32_t client, int enable);
uint32_t sensors_clients(void);

/* Raw-to-unit conversions (exposed for host unit tests). */
int32_t lsm6dso_accel_mg(int16_t raw);        /* FS = +-4 g: 0.122 mg/LSB */
int32_t lsm6dso_gyro_mdps(int16_t raw);       /* FS = +-500 dps: 17.50 mdps/LSB */
int32_t lsm6dso_temp_cdeg(int16_t raw);       /* 256 LSB/degC, 0 = 25 degC */
int32_t lps27hhw_pressure_pa_x10(int32_t raw24);  /* 4096 LSB/hPa */
int32_t ak09918_nt(int16_t raw);              /* 0.15 uT/LSB */

#endif
