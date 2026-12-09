#include "bme280.h"
#include "I2C_driver.h"
#include "pico/stdlib.h"

/* Registros internos del BME280 */
#define REG_ID        0xD0
#define REG_RESET     0xE0
#define REG_CTRL_HUM  0xF2
#define REG_STATUS    0xF3
#define REG_CTRL_MEAS 0xF4
#define REG_CONFIG    0xF5
#define REG_PRESS_MSB 0xF7

#define BME280_CHIP_ID 0x60

/* Coeficientes de calibración de fábrica */
typedef struct {
    uint16_t dig_T1;
    int16_t  dig_T2;
    int16_t  dig_T3;

    uint16_t dig_P1;
    int16_t  dig_P2;
    int16_t  dig_P3;
    int16_t  dig_P4;
    int16_t  dig_P5;
    int16_t  dig_P6;
    int16_t  dig_P7;
    int16_t  dig_P8;
    int16_t  dig_P9;

    uint8_t  dig_H1;
    int16_t  dig_H2;
    uint8_t  dig_H3;
    int16_t  dig_H4;
    int16_t  dig_H5;
    int8_t   dig_H6;
} bme280_calib_t;

static bme280_calib_t calib;
static int32_t t_fine;

/* Buffers estáticos persistentes requeridos por el driver no bloqueante */
static uint8_t s_tx_buf[2];
static uint8_t s_rx_buf[15];
static volatile bool s_xfer_done = false;
static volatile i2c_drv_status_t s_xfer_status = I2C_DRV_OK;

static void bme_i2c_cb(i2c_drv_status_t status) {
    s_xfer_status = status;
    s_xfer_done = true;
}

/* Helpers síncronos sobre tu driver asíncrono */
static bool write_reg_sync(i2c_inst_t *i2c, uint8_t addr, uint8_t reg, uint8_t val) {
    while (i2c_drv_is_busy(i2c)) {
        tight_loop_contents();
    }
    s_tx_buf[0] = reg;
    s_tx_buf[1] = val;
    s_xfer_done = false;

    if (i2c_drv_write(i2c, addr, s_tx_buf, 2, bme_i2c_cb) != I2C_DRV_OK) {
        return false;
    }
    while (!s_xfer_done) {
        tight_loop_contents();
    }
    return (s_xfer_status == I2C_DRV_OK);
}

static bool read_regs_sync(i2c_inst_t *i2c, uint8_t addr, uint8_t reg, uint8_t *dst, uint8_t len) {
    if (len > 15) return false;

    while (i2c_drv_is_busy(i2c)) {
        tight_loop_contents();
    }
    s_xfer_done = false;

    if (i2c_drv_read_reg(i2c, addr, reg, s_rx_buf, len, bme_i2c_cb) != I2C_DRV_OK) {
        return false;
    }
    while (!s_xfer_done) {
        tight_loop_contents();
    }
    if (s_xfer_status != I2C_DRV_OK) {
        return false;
    }
    for (uint8_t i = 0; i < len; i++) {
        dst[i] = s_rx_buf[i];
    }
    return true;
}

/* Fórmulas de compensación oficiales del datasheet Bosch BME280 */
static int32_t compensate_T(int32_t adc_T) {
    int32_t var1 = ((((adc_T >> 3) - ((int32_t)calib.dig_T1 << 1))) * ((int32_t)calib.dig_T2)) >> 11;
    int32_t var2 = (((((adc_T >> 4) - ((int32_t)calib.dig_T1)) *
                      ((adc_T >> 4) - ((int32_t)calib.dig_T1))) >> 12) * ((int32_t)calib.dig_T3)) >> 14;
    t_fine = var1 + var2;
    return (t_fine * 5 + 128) >> 8; /* Retorna °C * 100 */
}

static uint32_t compensate_P(int32_t adc_P) {
    int64_t var1 = ((int64_t)t_fine) - 128000;
    int64_t var2 = var1 * var1 * (int64_t)calib.dig_P6;
    var2 = var2 + ((var1 * (int64_t)calib.dig_P5) << 17);
    var2 = var2 + (((int64_t)calib.dig_P4) << 35);
    var1 = ((var1 * var1 * (int64_t)calib.dig_P3) >> 8) + ((var1 * (int64_t)calib.dig_P2) << 12);
    var1 = (((((int64_t)1) << 47) + var1)) * ((int64_t)calib.dig_P1) >> 33;

    if (var1 == 0) return 0; /* Evitar división por cero */

    int64_t p = 1048576 - adc_P;
    p = (((p << 31) - var2) * 3125) / var1;
    var1 = (((int64_t)calib.dig_P9) * (p >> 13) * (p >> 13)) >> 25;
    var2 = (((int64_t)calib.dig_P8) * p) >> 19;
    p = ((p + var1 + var2) >> 8) + (((int64_t)calib.dig_P7) << 4);
    return (uint32_t)p; /* Retorna Pa * 256 (Q24.8) */
}

static uint32_t compensate_H(int32_t adc_H) {
    int32_t v_x1_u32r = (t_fine - ((int32_t)76800));
    v_x1_u32r = (((((adc_H << 14) - (((int32_t)calib.dig_H4) << 20) -
                   (((int32_t)calib.dig_H5) * v_x1_u32r)) + ((int32_t)16384)) >> 15) *
                 (((((((v_x1_u32r * ((int32_t)calib.dig_H6)) >> 10) *
                      (((v_x1_u32r * ((int32_t)calib.dig_H3)) >> 11) + ((int32_t)32768))) >> 10) +
                    ((int32_t)2097152)) * ((int32_t)calib.dig_H2) + 8192) >> 14));
    v_x1_u32r = (v_x1_u32r - (((((v_x1_u32r >> 15) * (v_x1_u32r >> 15)) >> 7) *
                               ((int32_t)calib.dig_H1)) >> 4));
    v_x1_u32r = (v_x1_u32r < 0 ? 0 : v_x1_u32r);
    v_x1_u32r = (v_x1_u32r > 419430400 ? 419430400 : v_x1_u32r);
    return (uint32_t)(v_x1_u32r >> 12); /* Retorna %HR * 1024 (Q22.10) */
}

bool bme280_init(i2c_inst_t *i2c, uint8_t addr) {
    uint8_t id = 0;
    if (!read_regs_sync(i2c, addr, REG_ID, &id, 1) || id != BME280_CHIP_ID) {
        return false; /* No responde o no es un BME280 (el BMP280 devuelve 0x58) */
    }

    /* Soft reset */
    write_reg_sync(i2c, addr, REG_RESET, 0xB6);
    sleep_ms(10);

    /* Leer calibración en 3 bloques de <= 15 bytes */
    uint8_t c1[13], c2[13], c3[7];
    if (!read_regs_sync(i2c, addr, 0x88, c1, 13)) return false;
    if (!read_regs_sync(i2c, addr, 0x95, c2, 13)) return false;
    if (!read_regs_sync(i2c, addr, 0xE1, c3, 7))  return false;

    calib.dig_T1 = (uint16_t)(c1[1]  << 8 | c1[0]);
    calib.dig_T2 = (int16_t) (c1[3]  << 8 | c1[2]);
    calib.dig_T3 = (int16_t) (c1[5]  << 8 | c1[4]);

    calib.dig_P1 = (uint16_t)(c1[7]  << 8 | c1[6]);
    calib.dig_P2 = (int16_t) (c1[9]  << 8 | c1[8]);
    calib.dig_P3 = (int16_t) (c1[11] << 8 | c1[10]);
    calib.dig_P4 = (int16_t) (c2[0]  << 8 | c1[12]);
    calib.dig_P5 = (int16_t) (c2[2]  << 8 | c2[1]);
    calib.dig_P6 = (int16_t) (c2[4]  << 8 | c2[3]);
    calib.dig_P7 = (int16_t) (c2[6]  << 8 | c2[5]);
    calib.dig_P8 = (int16_t) (c2[8]  << 8 | c2[7]);
    calib.dig_P9 = (int16_t) (c2[10] << 8 | c2[9]);

    calib.dig_H1 = c2[12]; /* Registro 0xA1 */
    calib.dig_H2 = (int16_t)(c3[1] << 8 | c3[0]);
    calib.dig_H3 = c3[2];
    calib.dig_H4 = (int16_t)((c3[3] << 4) | (c3[4] & 0x0F));
    calib.dig_H5 = (int16_t)((c3[5] << 4) | (c3[4] >> 4));
    calib.dig_H6 = (int8_t)c3[6];

    /* Configuración: Oversampling x1 en Humedad, Temp y Presión; Modo Normal */
    if (!write_reg_sync(i2c, addr, REG_CTRL_HUM, 0x01))  return false; /* osrs_h = x1 */
    if (!write_reg_sync(i2c, addr, REG_CONFIG,   0xA0))  return false; /* t_sb = 1000ms, filter off */
    if (!write_reg_sync(i2c, addr, REG_CTRL_MEAS, 0x27)) return false; /* osrs_t=x1, osrs_p=x1, Normal */

    return true;
}

bool bme280_read(i2c_inst_t *i2c, uint8_t addr, bme280_data_t *out) {
    if (out == NULL) return false;

    /* Lectura en ráfaga (burst read) de los 8 bytes de datos (0xF7 a 0xFE) */
    uint8_t raw[8];
    if (!read_regs_sync(i2c, addr, REG_PRESS_MSB, raw, 8)) {
        return false;
    }

    int32_t adc_P = (int32_t)(((uint32_t)raw[0] << 12) | ((uint32_t)raw[1] << 4) | ((uint32_t)raw[2] >> 4));
    int32_t adc_T = (int32_t)(((uint32_t)raw[3] << 12) | ((uint32_t)raw[4] << 4) | ((uint32_t)raw[5] >> 4));
    int32_t adc_H = (int32_t)(((uint32_t)raw[6] << 8)  |  (uint32_t)raw[7]);

    int32_t  t_comp = compensate_T(adc_T);
    uint32_t p_comp = compensate_P(adc_P);
    uint32_t h_comp = compensate_H(adc_H);

    out->temperature_c = t_comp / 100.0f;
    out->pressure_hpa  = (p_comp / 256.0f) / 100.0f;
    out->humidity_pct  = h_comp / 1024.0f;

    return true;
}