
#include "CA_BME280.h"
#include "I2C_driver.h"
#include "hardware/i2c.h"
#include "pico/stdlib.h"

#define BME280_I2C   i2c0
#define I2C_TIMEOUT_US    50000   // 50 ms de espera máxima por transferencia
#define I2C_MAX_LECTURA   15      // límite del driver por lectur

// Registros
#define REG_ID          0xD0
#define REG_RESET       0xE0
#define REG_CTRL_HUM    0xF2
#define REG_CTRL_MEAS   0xF4
#define REG_CONFIG      0xF5
#define REG_DATA        0xF7   // presión, temperatura y humedad (8 bytes)
#define REG_CALIB_1     0x88   // 26 bytes
#define REG_CALIB_2     0xE1   // 7 bytes

#define BME280_CHIP_ID  0x60   // un BMP280 (sin humedad) daría 0x58

// Coeficientes de calibración (vienen de fábrica en cada chip)
static uint16_t T1; static int16_t T2, T3;
static uint16_t P1; static int16_t P2, P3, P4, P5, P6, P7, P8, P9;
static uint8_t  H1, H3; static int16_t H2, H4, H5; static int8_t H6;

static int32_t t_fine;

// ---------- I2C de bajo nivel ----------
static volatile bool g_listo;
static volatile i2c_drv_status_t g_resultado;
static uint8_t g_tx[2];            // persistente: el driver lo lee desde la ISR

// Callback: se ejecuta en la ISR, solo levanta banderas
static void on_fin(i2c_drv_status_t st) {
    g_resultado = st;
    g_listo = true;
}

// Espera el callback con timeout. true si terminó sin error.
static bool esperar_fin(void) {
    absolute_time_t limite = make_timeout_time_us(I2C_TIMEOUT_US);
    while (!g_listo) {
        if (time_reached(limite)) return false;
        tight_loop_contents();
    }
    return g_resultado == I2C_DRV_OK;
}

static bool escribir_reg(uint8_t reg, uint8_t valor) {
    g_tx[0] = reg;
    g_tx[1] = valor;
    g_listo = false;               // antes de lanzar, para no perder el callback
    if (i2c_drv_write(BME280_I2C, BME280_ADDR, g_tx, 2, on_fin) != I2C_DRV_OK)
        return false;
    return esperar_fin();
}



// Lee n bytes desde reg, en trozos de máximo 15 bytes
static bool leer_regs(uint8_t reg, uint8_t *dest, size_t n) {
    while (n > 0) {
        uint8_t k = (n > I2C_MAX_LECTURA) ? I2C_MAX_LECTURA : (uint8_t)n;

        g_listo = false;
        if (i2c_drv_read_reg(BME280_I2C, BME280_ADDR, reg, dest, k, on_fin) != I2C_DRV_OK)
            return false;
        if (!esperar_fin())
            return false;

        reg  += k;                 // los registros de calibración son consecutivos
        dest += k;
        n    -= k;
    }
    return true;
}

// ---------- Calibración ----------

static bool leer_calibracion(void) {
    uint8_t c1[26], c2[7];
    if (!leer_regs(REG_CALIB_1, c1, 26)) return false;
    if (!leer_regs(REG_CALIB_2, c2, 7))  return false;

    T1 = (uint16_t)(c1[1] << 8 | c1[0]);
    T2 = (int16_t)(c1[3] << 8 | c1[2]);
    T3 = (int16_t)(c1[5] << 8 | c1[4]);

    P1 = (uint16_t)(c1[7] << 8 | c1[6]);
    P2 = (int16_t)(c1[9]  << 8 | c1[8]);
    P3 = (int16_t)(c1[11] << 8 | c1[10]);
    P4 = (int16_t)(c1[13] << 8 | c1[12]);
    P5 = (int16_t)(c1[15] << 8 | c1[14]);
    P6 = (int16_t)(c1[17] << 8 | c1[16]);
    P7 = (int16_t)(c1[19] << 8 | c1[18]);
    P8 = (int16_t)(c1[21] << 8 | c1[20]);
    P9 = (int16_t)(c1[23] << 8 | c1[22]);

    H1 = c1[25];
    H2 = (int16_t)(c2[1] << 8 | c2[0]);
    H3 = c2[2];
    H4 = (int16_t)(((int8_t)c2[3] << 4) | (c2[4] & 0x0F));
    H5 = (int16_t)(((int8_t)c2[5] << 4) | (c2[4] >> 4));
    H6 = (int8_t)c2[6];
    return true;
}

// ---------- Fórmulas de compensación (datasheet Bosch) ----------

// Devuelve temperatura en centésimas de °C
static int32_t comp_temperatura(int32_t adc_T) {
    int32_t var1 = (((adc_T >> 3) - ((int32_t)T1 << 1)) * (int32_t)T2) >> 11;
    int32_t var2 = (((((adc_T >> 4) - (int32_t)T1) * ((adc_T >> 4) - (int32_t)T1)) >> 12)
                    * (int32_t)T3) >> 14;
    t_fine = var1 + var2;
    return (t_fine * 5 + 128) >> 8;
}

// Devuelve presión en Pa con 8 bits fraccionarios (Q24.8)
static uint32_t comp_presion(int32_t adc_P) {
    int64_t var1 = (int64_t)t_fine - 128000;
    int64_t var2 = var1 * var1 * (int64_t)P6;
    var2 = var2 + ((var1 * (int64_t)P5) << 17);
    var2 = var2 + (((int64_t)P4) << 35);
    var1 = ((var1 * var1 * (int64_t)P3) >> 8) + ((var1 * (int64_t)P2) << 12);
    var1 = (((((int64_t)1) << 47) + var1)) * ((int64_t)P1) >> 33;
    if (var1 == 0) return 0;   // evita división entre cero

    int64_t p = 1048576 - adc_P;
    p = (((p << 31) - var2) * 3125) / var1;
    var1 = (((int64_t)P9) * (p >> 13) * (p >> 13)) >> 25;
    var2 = (((int64_t)P8) * p) >> 19;
    p = ((p + var1 + var2) >> 8) + (((int64_t)P7) << 4);
    return (uint32_t)p;
}

// Devuelve humedad en %HR con 10 bits fraccionarios (Q22.10)
static uint32_t comp_humedad(int32_t adc_H) {
    int32_t v = t_fine - 76800;
    v = (((((adc_H << 14) - (((int32_t)H4) << 20) - (((int32_t)H5) * v)) + 16384) >> 15)
         * (((((((v * (int32_t)H6) >> 10) * (((v * (int32_t)H3) >> 11) + 32768)) >> 10)
              + 2097152) * (int32_t)H2 + 8192) >> 14));
    v = v - (((((v >> 15) * (v >> 15)) >> 7) * (int32_t)H1) >> 4);
    if (v < 0) v = 0;
    if (v > 419430400) v = 419430400;
    return (uint32_t)(v >> 12);
}

// ---------- API pública ----------

bool bme280_init(void) {
    if (!i2c_drv_init(BME280_I2C, BME280_SDA_GPIO, BME280_SCL_GPIO, 100 * 1000))
        return false;

    // Verificar que el chip responde y es un BME280
    uint8_t id = 0;
    if (!leer_regs(REG_ID, &id, 1) || id != BME280_CHIP_ID) return false;

    // Reset por software y esperar a que termine de arrancar
    escribir_reg(REG_RESET, 0xB6);
    sleep_ms(10);

    if (!leer_calibracion()) return false;

    // IMPORTANTE: ctrl_hum se escribe ANTES que ctrl_meas
    if (!escribir_reg(REG_CTRL_HUM, 0x01)) return false;  // humedad x1
    if (!escribir_reg(REG_CONFIG, 0x00))   return false;  // sin filtro
    // temperatura x1 (001), presión x1 (001), modo normal (11)
    if (!escribir_reg(REG_CTRL_MEAS, 0x27)) return false;

    sleep_ms(10);
    return true;
}

bool bme280_leer(float *temperatura, float *humedad, float *presion) {
    uint8_t d[8];
    if (!leer_regs(REG_DATA, d, 8)) return false;

    int32_t adc_P = ((int32_t)d[0] << 12) | ((int32_t)d[1] << 4) | (d[2] >> 4);
    int32_t adc_T = ((int32_t)d[3] << 12) | ((int32_t)d[4] << 4) | (d[5] >> 4);
    int32_t adc_H = ((int32_t)d[6] << 8)  |  d[7];

    // La temperatura va primero: calcula t_fine, que usan las otras dos
    *temperatura = comp_temperatura(adc_T) / 100.0f;
    *presion     = comp_presion(adc_P) / 256.0f / 100.0f;   // Pa -> hPa
    *humedad     = comp_humedad(adc_H) / 1024.0f;
    return true;
}