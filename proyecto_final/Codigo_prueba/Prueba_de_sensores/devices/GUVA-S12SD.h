/**
 * @file GUVA-S12SD.h
 * @brief Interfaz del controlador de lectura para el sensor analógico de radiación ultravioleta GUVA-S12SD.
 *
 * @details Define el pin GPIO y el canal ADC asignados en la Raspberry Pi Pico W, así como las
 * funciones públicas para inicializar la entrada analógica, leer el voltaje promedio entregado
 * por el fotodiodo UV y estimar el índice UV estándar.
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

#ifndef GUVA_S12SD_H
#define GUVA_S12SD_H

#include <stdint.h>

// Pin y canal ADC del sensor

/** @brief Pin GPIO de la Raspberry Pi Pico W conectado a la salida analógica del sensor GUVA-S12SD (GP26 = ADC0). */
#define GUVA_GPIO     26    // GP26 = ADC0

/** @brief Canal ADC correspondiente al pin @ref GUVA_GPIO (canal = GPIO - 26). */
#define GUVA_CANAL    0     // canal = GPIO - 26

/**
 * @brief Configura el pin GPIO asignado al sensor GUVA-S12SD en modo entrada analógica (ADC).
 *
 * @note El periférico ADC global (@c adc_init()) debe inicializarse previamente antes de leer muestras.
 */
// Inicializa el pin del sensor
void guva_init(void);

/**
 * @brief Realiza un promedio de lecturas del ADC y devuelve la tensión medida en voltios.
 *
 * @param[in] muestras Número de conversiones consecutivas del ADC a promediar.
 * @return Voltaje analógico promedio en el pin del sensor, expresado en voltios (V).
 */
// Devuelve el voltaje promedio en voltios
float guva_leer_voltaje(uint16_t muestras);

/**
 * @brief Calcula el índice de radiación ultravioleta (UV) aproximado a partir del voltaje medido.
 *
 * @details Aplica la relación lineal característica del módulo GUVA-S12SD, donde cada 0.1 V
 * de salida equivale aproximadamente a 1 unidad del índice UV.
 *
 * @param[in] muestras Número de conversiones consecutivas del ADC a promediar.
 * @return Valor estimado del índice UV (escala adimensional, típicamente de 0 a 11+).
 */
// Devuelve el índice UV aproximado
float guva_leer_indice_uv(uint16_t muestras);

#endif