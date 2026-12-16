#include "sensors.h"

#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "board.h"
#include "i2c.h"

#include "console.h"
#include "log.h"
#include "ui/ui.h"

/* ---------------------------------------------------------------- LSM6DSO (DS12140) */
#define LSM_WHO_AM_I   0x0F
#define LSM_CTRL1_XL   0x10      /* ODR_XL[7:4] FS_XL[3:2] */
#define LSM_CTRL2_G    0x11      /* ODR_G[7:4]  FS_G[3:2]  */
#define LSM_CTRL3_C    0x12      /* BDU bit 6, IF_INC bit 2 */
#define LSM_STATUS     0x1E      /* XLDA bit 0, GDA bit 1, TDA bit 2 */
#define LSM_OUT_TEMP_L 0x20      /* temp L/H, gyro X..Z L/H, accel X..Z L/H (14 bytes) */
#define LSM_ID         0x6C
#define LSM_ODR_52HZ   0x30      /* 0011 << 4 */
#define LSM_FS_XL_4G   0x08      /* 10 << 2 */
#define LSM_FS_G_500   0x04      /* 01 << 2 */
#define LSM_BDU_IFINC  0x44

/* ---------------------------------------------------------------- LPS27HHW (DS13317) */
#define LPS_WHO_AM_I   0x0F
#define LPS_CTRL_REG1  0x10      /* ODR[6:4], EN_LPFP bit 3, BDU bit 1 */
#define LPS_CTRL_REG2  0x11      /* IF_ADD_INC bit 4 */
#define LPS_STATUS     0x27      /* P_DA bit 0, T_DA bit 1 */
#define LPS_PRESS_XL   0x28      /* press XL/L/H, temp L/H (5 bytes) */
#define LPS_ID         0xB3
#define LPS_ODR_10HZ   0x20      /* 010 << 4 */
#define LPS_BDU        0x02

/* ---------------------------------------------------------------- AK09918 */
#define AK_ST1         0x10      /* DRDY bit 0 */
#define AK_HXL         0x11      /* HXL..HZH, then TMPS, ST2 (8 bytes up to ST2) */
#define AK_CNTL2       0x31      /* MODE: 0 power-down, 0x02 = 10 Hz continuous */
#define AK_MODE_10HZ   0x02

#define SAMPLE_PERIOD_MS 200u

static sensor_data_t data;
static volatile uint32_t clients;
static TaskHandle_t sensors_handle;
static int powered;

int32_t lsm6dso_accel_mg(int16_t raw)
{
    return (int32_t)raw * 122 / 1000;
}

int32_t lsm6dso_gyro_mdps(int16_t raw)
{
    return (int32_t)raw * 35 / 2;
}

int32_t lsm6dso_temp_cdeg(int16_t raw)
{
    return 2500 + (int32_t)raw * 100 / 256;
}

int32_t lps27hhw_pressure_pa_x10(int32_t raw24)
{
    /* sign-extend 24 bit, then hPa = raw / 4096 -> 0.1 Pa = raw * 1000 / 4096 */
    if (raw24 & 0x800000) {
        raw24 |= (int32_t)0xFF000000;
    }
    return (int32_t)((int64_t)raw24 * 1000 / 4096);
}

int32_t ak09918_nt(int16_t raw)
{
    return (int32_t)raw * 150;
}

static int16_t le16(const uint8_t *p)
{
    return (int16_t)(p[0] | (p[1] << 8));
}

void sensors_get(sensor_data_t *out)
{
    taskENTER_CRITICAL();
    *out = data;
    taskEXIT_CRITICAL();
}

uint32_t sensors_clients(void)
{
    return clients;
}

void sensors_request(uint32_t client, int enable)
{
    taskENTER_CRITICAL();
    if (enable) {
        clients |= client;
    } else {
        clients &= ~client;
    }
    taskEXIT_CRITICAL();
    if (sensors_handle) {
        xTaskNotifyGive(sensors_handle);
    }
}

static int wr(uint32_t bus, uint8_t addr, uint8_t reg, uint8_t v)
{
    return i2c_write_reg(bus, addr, reg, v) == I2C_OK ? 0 : -1;
}

static void power(int on)
{
    int err = 0;
    if (on) {
        err |= wr(BOARD_IMU_I2C, LSM6DSO_ADDR, LSM_CTRL3_C, LSM_BDU_IFINC);
        err |= wr(BOARD_IMU_I2C, LSM6DSO_ADDR, LSM_CTRL1_XL, LSM_ODR_52HZ | LSM_FS_XL_4G);
        err |= wr(BOARD_IMU_I2C, LSM6DSO_ADDR, LSM_CTRL2_G, LSM_ODR_52HZ | LSM_FS_G_500);
        err |= wr(BOARD_SENSOR_I2C, LPS27HHW_ADDR, LPS_CTRL_REG1, LPS_ODR_10HZ | LPS_BDU);
        err |= wr(BOARD_SENSOR_I2C, AK09918_ADDR, AK_CNTL2, AK_MODE_10HZ);
    } else {
        err |= wr(BOARD_IMU_I2C, LSM6DSO_ADDR, LSM_CTRL1_XL, 0);
        err |= wr(BOARD_IMU_I2C, LSM6DSO_ADDR, LSM_CTRL2_G, 0);
        err |= wr(BOARD_SENSOR_I2C, LPS27HHW_ADDR, LPS_CTRL_REG1, 0);
        err |= wr(BOARD_SENSOR_I2C, AK09918_ADDR, AK_CNTL2, 0);
    }
    powered = on;
    if (err) {
        data.errors++;
    }
    log_event("GTS2:SENSORS:%s err=%d", on ? "ON" : "OFF", err ? 1 : 0);
}

static void sample(void)
{
    sensor_data_t n = data;
    uint8_t st = 0, buf[14];

    n.imu_ok = 0;
    if (i2c_read_regs(BOARD_IMU_I2C, LSM6DSO_ADDR, LSM_STATUS, &st, 1) == I2C_OK) {
        if ((st & 0x03) == 0x03 &&
            i2c_read_regs(BOARD_IMU_I2C, LSM6DSO_ADDR, LSM_OUT_TEMP_L, buf, 14) == I2C_OK) {
            n.imu_temp_cdeg = lsm6dso_temp_cdeg(le16(&buf[0]));
            for (int i = 0; i < 3; i++) {
                n.gyro_mdps[i] = lsm6dso_gyro_mdps(le16(&buf[2 + 2 * i]));
                n.accel_mg[i] = lsm6dso_accel_mg(le16(&buf[8 + 2 * i]));
            }
            n.imu_ok = 1;
        }
    } else {
        n.errors++;
    }

    n.baro_ok = 0;
    if (i2c_read_regs(BOARD_SENSOR_I2C, LPS27HHW_ADDR, LPS_STATUS, &st, 1) == I2C_OK) {
        if ((st & 0x03) == 0x03 &&
            i2c_read_regs(BOARD_SENSOR_I2C, LPS27HHW_ADDR, LPS_PRESS_XL, buf, 5) == I2C_OK) {
            int32_t raw = (int32_t)buf[0] | ((int32_t)buf[1] << 8) | ((int32_t)buf[2] << 16);
            n.pressure_pa_x10 = lps27hhw_pressure_pa_x10(raw);
            n.baro_temp_cdeg = le16(&buf[3]);
            n.baro_ok = 1;
        }
    } else {
        n.errors++;
    }

    n.mag_ok = 0;
    if (i2c_read_regs(BOARD_SENSOR_I2C, AK09918_ADDR, AK_ST1, &st, 1) == I2C_OK) {
        /* Reading through ST2 (0x18) ends the measurement, as the datasheet requires. */
        if ((st & 0x01) && i2c_read_regs(BOARD_SENSOR_I2C, AK09918_ADDR, AK_HXL, buf, 8) == I2C_OK) {
            for (int i = 0; i < 3; i++) {
                n.mag_nt[i] = ak09918_nt(le16(&buf[2 * i]));
            }
            n.mag_ok = 1;
        }
    } else {
        n.errors++;
    }

    n.seq++;
    taskENTER_CRITICAL();
    data = n;
    taskEXIT_CRITICAL();
    ui_notify(UI_EVT_SENSORS);
}

static void print_data(void)
{
    sensor_data_t d;
    sensors_get(&d);
    console_reply("seq=%u clients=%u errors=%u", (unsigned)d.seq, (unsigned)clients, (unsigned)d.errors);
    console_reply("imu=%d accel_mg=%d,%d,%d gyro_mdps=%d,%d,%d temp_cdeg=%d", d.imu_ok,
                  (int)d.accel_mg[0], (int)d.accel_mg[1], (int)d.accel_mg[2], (int)d.gyro_mdps[0],
                  (int)d.gyro_mdps[1], (int)d.gyro_mdps[2], (int)d.imu_temp_cdeg);
    console_reply("baro=%d pressure_pa_x10=%d temp_cdeg=%d", d.baro_ok, (int)d.pressure_pa_x10,
                  (int)d.baro_temp_cdeg);
    console_reply("mag=%d mag_nt=%d,%d,%d", d.mag_ok, (int)d.mag_nt[0], (int)d.mag_nt[1], (int)d.mag_nt[2]);
}

static int cmd_sensors(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "on") == 0) {
        sensors_request(SENSOR_CLIENT_CONSOLE, 1);
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "off") == 0) {
        sensors_request(SENSOR_CLIENT_CONSOLE, 0);
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "wait") == 0) {
        /* Wait for a new sample after the current one (tests). */
        uint32_t seq = data.seq;
        for (int i = 0; i < 50 && data.seq == seq; i++) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
    print_data();
    return 0;
}

void sensors_init(void)
{
    console_register("sensors", "sensors [on|off|wait]: latest sample", cmd_sensors);
}

void sensors_task(void *arg)
{
    (void)arg;
    sensors_handle = xTaskGetCurrentTaskHandle();
    power(0);                                     /* known state: everything powered down */
    for (;;) {
        if (clients) {
            if (!powered) {
                power(1);
            }
            sample();
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(SAMPLE_PERIOD_MS));
        } else {
            if (powered) {
                power(0);
            }
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        }
    }
}
