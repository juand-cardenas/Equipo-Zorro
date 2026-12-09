/**
 * @file logger_sd.h
 * @brief Interfaz del módulo de registro histórico de datos meteorológicos en tarjeta microSD (CSV).
 *
 * @details Define la estructura de registro de mediciones (@ref registro_meteo_t) y las funciones
 * públicas para montar el sistema de archivos FatFs, inicializar el archivo CSV y almacenar
 * periódicamente las muestras de los sensores junto con la marca de tiempo del RTC DS3231.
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

#ifndef LOGGER_SD_H
#define LOGGER_SD_H

#include <stdbool.h>
#include <stdint.h>
#include "DS3231_Reloj.h"

/**
 * @struct registro_meteo_t
 * @brief Estructura que agrupa una muestra completa de todos los sensores meteorológicos.
 */
typedef struct {
    DS3231_Reloj_fecha_t fecha;     /**< Fecha y hora leídas desde el reloj de tiempo real DS3231. */
    bool hora_ok;                   /**< Indica si la lectura de fecha y hora del RTC fue válida. */
    float indice_uv;                /**< Índice de radiación ultravioleta (UV). */
    float lluvia_pct;               /**< Porcentaje estimado de intensidad de lluvia (0 % a 100 %). */
    float viento_ms;                /**< Velocidad promedio del viento en metros por segundo (m/s). */
    float rafaga_ms;                /**< Velocidad máxima de ráfaga de viento en metros por segundo (m/s). */
    uint8_t beaufort;               /**< Grado de intensidad del viento en la escala de Beaufort (0 a 12). */
    bool veleta_ok;                 /**< Indica si la lectura del sensor de dirección del viento es válida. */
    float direccion_deg;            /**< Dirección del viento en grados azimutales (0.0° a 360.0°). */
    const char *direccion_cardinal; /**< Cadena con el punto cardinal del viento (ej. "N", "NE", "SO"). */
    bool bme_ok;                    /**< Indica si la lectura del sensor ambiental BME280 fue exitosa. */
    float temp_c;                   /**< Temperatura ambiente en grados Celsius (°C). */
    float hum_pct;                  /**< Humedad relativa del aire en porcentaje (%). */
    float pres_hpa;                 /**< Presión atmosférica en hectopascales (hPa). */
} registro_meteo_t;

/**
 * @brief Monta el sistema de archivos FatFs en la tarjeta microSD y prepara el archivo CSV.
 *
 * @details Realiza el montaje inmediato de la unidad lógica, abre o crea el archivo @c datos.csv
 * en modo escritura al final y escribe la fila de encabezados si el archivo está vacío.
 *
 * @return true Si el sistema de archivos se montó y el archivo CSV quedó listo para escribir.
 * @return false Si falló el montaje de la tarjeta SD o la apertura/escritura inicial del archivo.
 */
bool logger_sd_init(void);

/**
 * @brief Formatea y guarda un registro meteorológico como una nueva fila en el archivo CSV.
 *
 * @details Construye una línea CSV con los datos disponibles (dejando campos vacíos si algún
 * sensor reportó fallo mediante su bandera @c _ok), la añade al final de @c datos.csv y cierra
 * el archivo para garantizar el vaciado de caché en la tabla FAT.
 *
 * @param[in] r Puntero constante a la estructura @ref registro_meteo_t con los datos a registrar.
 * @return true Si la línea se formateó, escribió y cerró correctamente en la tarjeta SD.
 * @return false Si la SD no está montada, @p r es NULL o ocurrió un error de escritura FatFs.
 */
bool logger_sd_guardar(const registro_meteo_t *r);

#endif /* LOGGER_SD_H */