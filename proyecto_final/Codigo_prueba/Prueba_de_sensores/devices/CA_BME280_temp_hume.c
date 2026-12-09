/**
 * @file CA_BME280_temp_hume.c
 * @brief Implementación del driver del sensor Bosch BME280 sobre I2C síncrono.
 *
 * @details Contiene el mapa de registros internos, la lectura de los 33 bytes de coeficientes de
 * calibración de fábrica (T1-T3, P1-P9, H1-H6) y las rutinas aritméticas de compensación de
 * temperatura, presión y humedad definidas por el fabricante.
 *
 * @project Meteoro (Estación Meteorológica)
 * @course Electrónica Digital III
 * @institution Facultad de Ingeniería - Programa de Ingeniería Electrónica, Universidad de Antioquia
 * @date 9 de septiembre de 2026
 * @authors
 * - Juan Diego Carrera Quintero
 * - Daniel Eduardo Lopez Rodriguez
 * - Juan David Cardenas Lozano
 * - Brahiam Gomez Murillo
 */

#include "CA_BME280_temp_hume.h"
#include "i2c_sync.h" 
#include "hardware/i2c.h"
#include "pico/stdlib.h"

/** @brief Instancia del periférico I2C hardware utilizada para el sensor BME280. */
#define BME280_I2C   i2c0

/** @brief Tiempo máximo de espera por transferencia I2C en microsegundos (50 ms). */
#define I2C_TIMEOUT_US    50000   // 50 ms de espera máxima por transferencia

/** @brief Cantidad máxima de bytes por transacción I2C del controlador subyacente. */
#define I2C_MAX_LECTURA   15      // límite del driver por lectur

// Registros

/** @brief Registro de identificación del dispositivo (Chip ID). */
#define REG_ID          0xD0

/** @brief Registro de reinicio por software (escribir 0xB6 para reiniciar). */
#define REG_RESET       0xE0

/** @brief Registro de control de sobremuestreo de humedad. */
#define REG_CTRL_HUM    0xF2

/** @brief Registro de control de sobremuestreo de temperatura/presión y modo de operación. */
#define REG_CTRL_MEAS   0xF4

/** @brief Registro de configuración de tiempo de espera (standby) y filtro IIR. */
#define REG_CONFIG      0xF5

/** @brief Registro inicial del bloque de datos crudos (presión, temperatura y humedad, 8 bytes). */
#define REG_DATA        0xF7   // presión, temperatura y humedad (8 bytes)

/** @brief Registro inicial del primer bloque de calibración de fábrica (26 bytes: T1..T3, P1..P9, H1). */
#define REG_CALIB_1     0x88   // 26 bytes

/** @brief Registro inicial del segundo bloque de calibración de fábrica (7 bytes: H2..H6). */
#define REG_CALIB_2     0xE1   // 7 bytes

/** @brief Valor esperado en @ref REG_ID para identificar un sensor BME280 auténtico. */
#define BME280_CHIP_ID  0x60   // un BMP280 (sin humedad) daría 0x58

// Coeficientes de calibración (vienen de fábrica en cada chip)

/** @brief Coeficiente de calibración de temperatura T1 (sin signo). */
static uint16_t T1;

/** @brief Coeficientes de calibración de temperatura T2 y T3 (con signo). */
static int16_t T2, T3;

/** @brief Coeficiente de calibración de presión P1 (sin signo). */
static uint16_t P1;

/** @brief Coeficientes de calibración de presión P2 a P9 (con signo). */
static int16_t P2, P3, P4, P5, P6, P7, P8, P9;

/** @brief Coeficientes de calibración de humedad H1 y H3 (sin signo). */
static uint8_t  H1, H3;

/** @brief Coeficientes de calibración de humedad H2, H4 y H5 (con signo). */
static int16_t H2, H4, H5;

/** @brief Coeficiente de calibración de humedad H6 (8 bits con signo). */
static int8_t H6;

/** @brief Variable global interna de temperatura fina usada para compensar presión y humedad. */
static int32_t t_fine;



// Espera el callback con timeout. true si terminó sin error.

/**
 * @brief Escribe un byte en un registro interno del sensor BME280 mediante I2C síncrono.
 *
 * @param[in] reg Dirección del registro interno destino.
 * @param[in] valor Dato de 8 bits a escribir en el registro.
 * @return true Si la escritura I2C finalizó correctamente.
 * @return false Si ocurrió un error de bus o NACK.
 */
static bool escribir_reg(uint8_t reg, uint8_t valor) {
    uint8_t buf[2] = { reg, valor };
    return i2c_sync_write(BME280_I2C, BME280_ADDR, buf, 2);
}



/**
 * @brief Lee uno o más registros consecutivos del sensor BME280 mediante I2C síncrono.
 *
 * @param[in] reg Dirección del registro inicial a leer.
 * @param[out] dest Puntero al búfer donde se depositarán los bytes leídos.
 * @param[in] n Cantidad de bytes a leer.
 * @return true Si la lectura I2C se completó sin errores.
 * @return false Si falló la transferencia I2C.
 */
// Lee n bytes desde reg, en trozos de máximo 15 bytes
static bool leer_regs(uint8_t reg, uint8_t *dest, size_t n) {
    return i2c_sync_read_reg(BME280_I2C, BME280_ADDR, reg, dest, n);
}

// ---------- Calibración ----------

/**
 * @brief Lee y decodifica los coeficientes de calibración almacenados en la memoria NVM del BME280.
 *
 * @return true Si ambos bloques de calibración (@ref REG_CALIB_1 y @ref REG_CALIB_2) se leyeron bien.
 * @return false Si falló la lectura I2C de alguno de los bloques.
 */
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

/**
 * @brief Compensa la lectura cruda de temperatura y actualiza la variable global @ref t_fine.
 *
 * @param[in] adc_T Valor crudo de 20 bits leído del ADC de temperatura del BME280.
 * @return Temperatura compensada expresada en centésimas de grado Celsius (ej. 2534 = 25.34 °C).
 */
// Devuelve temperatura en centésimas de °C
static int32_t comp_temperatura(int32_t adc_T) {
    int32_t var1 = (((adc_T >> 3) - ((int32_t)T1 << 1)) * (int32_t)T2) >> 11;
    int32_t var2 = (((((adc_T >> 4) - (int32_t)T1) * ((adc_T >> 4) - (int32_t)T1)) >> 12)
- (int32_t)T3) >> 14;
    t_fine = var1 + var2;
    return (t_fine * 5 + 128) >> 8;
}

/**
 * @brief Compensa la lectura cruda de presión atmosférica usando @ref t_fine.
 *
 * @param[in] adc_P Valor crudo de 20 bits leído del ADC de presión del BME280.
 * @return Presión atmosférica en Pascales en formato de punto fijo Q24.8 (dividir por 256 para Pa),
 * o 0 si se detecta división por cero.
 */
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

/**
 * @brief Compensa la lectura cruda de humedad relativa usando @ref t_fine.
 *
 * @param[in] adc_H Valor crudo de 16 bits leído del ADC de humedad del BME280.
 * @return Humedad relativa en %HR en formato de punto fijo Q22.10 (dividir por 1024 para %HR),
 * saturada al rango válido [0 %, 100 %].
 */
// Devuelve humedad en %HR con 10 bits fraccionarios (Q22.10)
static uint32_t comp_humedad(int32_t adc_H) {
    int32_t v = t_fine - 76800;
    v = (((((adc_H << 14) - (((int32_t)H4) << 20) - (((int32_t)H5) * v)) + 16384) >> 15)
- (((((((v * (int32_t)H6) >> 10) * (((v * (int32_t)H3) >> 11) + 32768)) >> 10)
              + 2097152) * (int32_t)H2 + 8192) >> 14));
    v = v - (((((v >> 15) * (v >> 15)) >> 7) * (int32_t)H1) >> 4);
    if (v < 0) v = 0;
    if (v > 419430400) v = 419430400;
    return (uint32_t)(v >> 12);
}

// ---------- API pública ----------

bool bme280_init(void) {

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