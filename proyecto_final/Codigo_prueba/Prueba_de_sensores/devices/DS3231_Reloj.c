/**
 * @file DS3231_Reloj.c
 * @brief Implementación del driver I2C síncrono para el reloj de tiempo real DS3231.
 *
 * @details Gestiona las transferencias I2C con política de reintentos, conversión entre formato
 * binario y BCD (Binary-Coded Decimal), cálculo del día de la semana mediante congruencia de
 * Sakamoto, lectura/escritura de calendario y programación de interrupciones de Alarma 1.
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

#include "DS3231_Reloj.h"
#include "i2c_sync.h"
#include "pico/stdlib.h"

/** @brief Instancia del periférico I2C hardware utilizada para comunicarse con el DS3231. */
#define RTC_I2C        i2c0

/** @brief Número máximo de intentos de transacción I2C antes de reportar fallo. */
#define RTC_REINTENTOS  5

/** @brief Tiempo de espera en milisegundos entre reintentos de comunicación I2C. */
#define RTC_PAUSA_MS    30

/** @brief Dirección del registro inicial de segundos (0x00) del mapa de memoria del DS3231. */
#define REG_SEGUNDOS   0x00

/** @brief Dirección del registro inicial de configuración de Alarma 1 (0x07). */
#define REG_ALARMA1    0x07

/** @brief Dirección del registro de control del DS3231 (0x0E). */
#define REG_CONTROL    0x0E

/** @brief Dirección del registro de estado del DS3231 (0x0F). */
#define REG_ESTADO     0x0F

/** @brief Bit 2 de @ref REG_CONTROL: selecciona salida de interrupción (INT) en lugar de onda cuadrada. */
#define CTRL_INTCN     0x04   // INT/SQW funciona como salida de alarma

/** @brief Bit 0 de @ref REG_CONTROL: habilita la generación de interrupción por Alarma 1. */
#define CTRL_A1IE      0x01   // habilita la interrupción de la alarma 1

/** @brief Bit 7 de @ref REG_ESTADO: bandera de detención del oscilador (Oscillator Stop Flag). */
#define EST_OSF        0x80   // oscilador se detuvo: hora no confiable

/** @brief Bit 0 de @ref REG_ESTADO: bandera de coincidencia de Alarma 1 (Alarm 1 Flag). */
#define EST_A1F        0x01

/** @brief Bit 1 de @ref REG_ESTADO: bandera de coincidencia de Alarma 2 (Alarm 2 Flag). */
#define EST_A2F        0x02

/**
 * @brief Convierte un número decimal (0 a 99) a su representación BCD de 8 bits.
 *
 * @param[in] v Valor entero binario sin signo (0..99).
 * @return Byte codificado en BCD (nibble alto = decenas, nibble bajo = unidades).
 */
static uint8_t bin2bcd(uint8_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

/**
 * @brief Convierte un byte codificado en BCD a su valor entero binario equivalente.
 *
 * @param[in] v Byte en formato BCD.
 * @return Valor entero decimal correspondiente (0..99).
 */
static uint8_t bcd2bin(uint8_t v) { return (uint8_t)(((v >> 4) * 10) + (v & 0x0F)); }

/**
 * @brief Escribe una secuencia de bytes en el DS3231 por I2C con reintentos automáticos.
 *
 * @param[in] b Puntero al búfer de datos a transmitir (el primer byte suele ser el registro destino).
 * @param[in] n Cantidad total de bytes a escribir.
 * @return true Si la escritura tuvo éxito en alguno de los @ref RTC_REINTENTOS intentos.
 * @return false Si todos los intentos de escritura fallaron.
 */
static bool rtc_write(const uint8_t *b, size_t n) {
    for (int i = 0; i < RTC_REINTENTOS; i++) {
        if (i2c_sync_write(RTC_I2C, DS3231_Reloj_ADDR, b, n)) return true;
        sleep_ms(RTC_PAUSA_MS);
    }
    return false;
}

/**
 * @brief Lee una secuencia de registros desde el DS3231 por I2C con reintentos automáticos.
 *
 * @param[in] reg Dirección del registro inicial a leer.
 * @param[out] d Puntero al búfer de destino donde se guardarán los bytes leídos.
 * @param[in] n Cantidad de bytes a leer.
 * @return true Si la lectura tuvo éxito en alguno de los @ref RTC_REINTENTOS intentos.
 * @return false Si todos los intentos de lectura fallaron.
 */
static bool rtc_read(uint8_t reg, uint8_t *d, size_t n) {
    for (int i = 0; i < RTC_REINTENTOS; i++) {
        if (i2c_sync_read_reg(RTC_I2C, DS3231_Reloj_ADDR, reg, d, n)) return true;
        sleep_ms(RTC_PAUSA_MS);
    }
    return false;
}


/**
 * @brief Calcula el día de la semana (1 = domingo .. 7 = sábado) mediante el algoritmo de Sakamoto.
 *
 * @param[in] y Año completo (ej. 2026).
 * @param[in] m Mes del año (1..12).
 * @param[in] d Día del mes (1..31).
 * @return Número de día de la semana codificado entre 1 y 7 según convención del DS3231.
 */
static uint8_t dia_semana(uint16_t y, uint8_t m, uint8_t d) {   // 1 = domingo
    static const uint8_t t[] = {0,3,2,5,0,3,5,1,4,6,2,4};
    if (m < 3) y -= 1;
    return (uint8_t)((y + y/4 - y/100 + y/400 + t[m-1] + d) % 7 + 1);
}

/**
 * @brief Lee el contenido actual del registro de estado (@ref REG_ESTADO) del DS3231.
 *
 * @param[out] est Puntero donde se almacenará el byte del registro de estado.
 * @return true Si la lectura fue exitosa.
 * @return false Si ocurrió un error de comunicación I2C.
 */
static bool leer_estado(uint8_t *est) {
    return rtc_read(REG_ESTADO, est, 1);
}

/**
 * @brief Limpia las banderas de alarma (@ref EST_A1F y @ref EST_A2F) preservando @ref EST_OSF.
 *
 * @details Al poner en cero los bits de interrupción de alarma en @ref REG_ESTADO, el DS3231
 * libera (pone en alta impedancia) la línea física de salida @c INT/SQW.
 *
 * @return true Si el registro de estado se actualizó correctamente.
 * @return false Si falló la lectura o escritura por I2C.
 */
// Borra A1F/A2F sin tocar OSF. Suelta la línea INT.
static bool borrar_alarmas(void) {
    uint8_t est;
    if (!leer_estado(&est)) return false;
    uint8_t buf[2] = { REG_ESTADO, (uint8_t)(est & ~(EST_A1F | EST_A2F)) };
    return rtc_write( buf, 2);
}

bool DS3231_Reloj_init(void) {
    // EOSC=0 (oscilador activo también con pila), INTCN=1, A1IE=1, A2IE=0
    uint8_t buf[2] = { REG_CONTROL, CTRL_INTCN | CTRL_A1IE };
    return rtc_write( buf, 2);
}

bool DS3231_Reloj_hora_perdida(void) {
    uint8_t est;
    if (!leer_estado(&est)) return true;
    return (est & EST_OSF) != 0;
}

bool DS3231_Reloj_set_fecha(const DS3231_Reloj_fecha_t *f) {
    uint8_t buf[8] = {
        REG_SEGUNDOS,
        bin2bcd(f->seg),
        bin2bcd(f->min),
        bin2bcd(f->hora),                       // modo 24 h (bit 6 = 0)
        dia_semana(f->anio, f->mes, f->dia),
        bin2bcd(f->dia),
        bin2bcd(f->mes),
        bin2bcd((uint8_t)(f->anio - 2000))
    };
    if (!rtc_write( buf, 8)) return false;

    // Hora válida: limpiar OSF y alarmas
    uint8_t est[2] = { REG_ESTADO, 0x00 };
    return rtc_write(est, 2);
}

bool DS3231_Reloj_leer_fecha(DS3231_Reloj_fecha_t *f) {
    uint8_t d[7];
    if (!rtc_read( REG_SEGUNDOS, d, 7)) return false;

    f->seg  = bcd2bin(d[0] & 0x7F);
    f->min  = bcd2bin(d[1] & 0x7F);
    f->hora = bcd2bin(d[2] & 0x3F);
    f->dia  = bcd2bin(d[4] & 0x3F);
    f->mes  = bcd2bin(d[5] & 0x1F);
    f->anio = (uint16_t)(2000 + bcd2bin(d[6]));
    return true;
}

bool DS3231_Reloj_programar_alarma(const DS3231_Reloj_fecha_t *base, uint32_t segundos) {
    if (segundos == 0 || segundos >= 86400u) return false;

    uint32_t sod = (uint32_t)base->hora * 3600u + (uint32_t)base->min * 60u + base->seg;
    sod = (sod + segundos) % 86400u;

    // A1M1..A1M3 = 0 (compara seg, min y hora); A1M4 = 1 (ignora el día)
    uint8_t buf[5] = {
        REG_ALARMA1,
        bin2bcd((uint8_t)(sod % 60u)),
        bin2bcd((uint8_t)((sod / 60u) % 60u)),
        bin2bcd((uint8_t)(sod / 3600u)),
        0x80
    };
    if (!rtc_write( buf, 5)) return false;

    return borrar_alarmas();   // después de escribir: evita un disparo falso
}