/**
 * @file DS3231_Reloj.h
 * @brief Interfaz del controlador I2C para el reloj de tiempo real (RTC) Maxim DS3231.
 *
 * @details Define la dirección I2C del dispositivo, el pin de interrupción de alarma, la estructura
 * de fecha y hora (@ref DS3231_Reloj_fecha_t) y las funciones públicas para inicializar el RTC,
 * verificar la integridad del oscilador, leer/ajustar la fecha y programar alarmas periódicas.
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

#ifndef DS3231_Reloj_H
#define DS3231_Reloj_H

#include <stdbool.h>
#include <stdint.h>

/** @brief Dirección I2C de 7 bits fija del reloj de tiempo real DS3231. */
#define DS3231_Reloj_ADDR      0x68

/** @brief Pin GPIO de la Raspberry Pi Pico W conectado a la salida SQW/INT de alarma del DS3231. */
#define DS3231_Reloj_INT_GPIO  6        // pin SQW/INT del módulo

/**
 * @struct DS3231_Reloj_fecha_t
 * @brief Estructura que representa una marca completa de fecha y hora calendario.
 */
typedef struct {
    uint16_t anio;   /**< Año calendario en formato completo (2000 a 2099). */
    uint8_t  mes;    /**< Mes del año (1 a 12). */
    uint8_t  dia;    /**< Día del mes (1 a 31). */
    uint8_t  hora;   /**< Hora del día en formato de 24 horas (0 a 23). */
    uint8_t  min;    /**< Minutos de la hora (0 a 59). */
    uint8_t  seg;    /**< Segundos del minuto (0 a 59). */
} DS3231_Reloj_fecha_t;

/**
 * @brief Inicializa el RTC DS3231 habilitando su oscilador interno y la interrupción de Alarma 1.
 *
 * @details Configura el registro de control para mantener el oscilador activo incluso con respaldo
 * de batería (@c EOSC = 0), establecer el pin multifunción en modo interrupción (@c INTCN = 1) y
 * habilitar la máscara de interrupción de la Alarma 1 (@c A1IE = 1).
 *
 * @return true Si el registro de control se escribió correctamente por I2C.
 * @return false Si el módulo DS3231 no respondió en el bus I2C.
 */
// Activa el oscilador y deja la línea INT en modo alarma 1. false si no responde.
bool DS3231_Reloj_init(void);

/**
 * @brief Verifica si el reloj perdió la sincronización de tiempo (bandera Oscillator Stop Flag).
 *
 * @details Consulta el bit @c OSF del registro de estado del DS3231, el cual se activa cuando el
 * oscilador se detiene por falta de alimentación principal y batería de respaldo agotada.
 *
 * @return true Si el oscilador se detuvo (hora no confiable) o falló la lectura I2C.
 * @return false Si el reloj mantuvo la cuenta de tiempo ininterrumpidamente.
 */
// true si el reloj perdió la hora (pila agotada o primer uso).
bool DS3231_Reloj_hora_perdida(void);

/**
 * @brief Establece la fecha y hora actuales en el RTC DS3231 y limpia las banderas de estado.
 *
 * @details Convierte los campos decimales a formato BCD, calcula automáticamente el día de la
 * semana, escribe los 7 registros de calendario en formato 24 horas y limpia el bit @c OSF.
 *
 * @param[in] f Puntero constante a la estructura @ref DS3231_Reloj_fecha_t con la fecha a grabar.
 * @return true Si la escritura en los registros de tiempo y estado fue exitosa.
 * @return false Si ocurrió un error de comunicación I2C.
 */
bool DS3231_Reloj_set_fecha(const DS3231_Reloj_fecha_t *f);

/**
 * @brief Lee la fecha y hora actuales desde los registros del RTC DS3231.
 *
 * @param[out] f Puntero a la estructura @ref DS3231_Reloj_fecha_t donde se almacenará la lectura.
 * @return true Si los 7 bytes de tiempo se leyeron y decodificaron correctamente desde BCD.
 * @return false Si falló la lectura en el bus I2C.
 */
bool DS3231_Reloj_leer_fecha(DS3231_Reloj_fecha_t *f);

/**
 * @brief Programa la Alarma 1 del DS3231 para dispararse tras un intervalo de segundos dado.
 *
 * @details Suma @p segundos a la hora indicada en @p base (módulo 86400 s), configura la Alarma 1
 * para coincidir por hora, minuto y segundo (ignorando el día del mes) y limpia las banderas de
 * disparo previas para liberar la línea física @c INT/SQW (activo en bajo).
 *
 * @param[in] base Puntero a la fecha/hora de referencia a partir de la cual calcular el disparo.
 * @param[in] segundos Retardo deseado para la alarma en segundos (rango válido: 1 a 86399).
 * @return true Si la alarma se programó y las banderas previas se borraron con éxito.
 * @return false Si @p segundos está fuera de rango o falló la comunicación I2C.
 */
// Programa la alarma para base + segundos (1..86399) y libera la línea INT.
bool DS3231_Reloj_programar_alarma(const DS3231_Reloj_fecha_t *base, uint32_t segundos);

#endif