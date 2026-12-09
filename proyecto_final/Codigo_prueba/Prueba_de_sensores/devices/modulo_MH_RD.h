/**
 * @file modulo_MH_RD.h
 * @brief Interfaz del controlador de lectura para el sensor analógico de lluvia/humedad superficial MH-RD.
 *
 * @details Define el pin GPIO y el canal ADC asignados en la Raspberry Pi Pico W, junto con las
 * funciones públicas para inicializar la entrada analógica, medir la tensión de salida de la
 * placa detectora y calcular el porcentaje estimado de presencia de lluvia o humedad.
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

#ifndef modulo_MH_RD
#define modulo_MH_RD

#include <stdint.h>

// Pin y canal ADC del sensor

/** @brief Pin GPIO de la Raspberry Pi Pico W conectado a la salida analógica (AO) del módulo MH-RD (GP27 = ADC1). */
#define LLUVIA_GPIO     27    // GP27 = ADC1

/** @brief Canal ADC correspondiente al pin @ref LLUVIA_GPIO (canal = GPIO - 26). */
#define LLUVIA_CANAL        1     // canal = GPIO - 26

/**
 * @brief Configura el pin GPIO asignado al sensor de lluvia MH-RD en modo entrada analógica (ADC).
 *
 * @note El periférico ADC global (@c adc_init()) debe haberse inicializado previamente.
 */
// Inicializa el pin del sensor
void lluvia_init(void);

/**
 * @brief Realiza un promedio de lecturas del ADC y devuelve la tensión medida en voltios.
 *
 * @param[in] muestras Cantidad de conversiones consecutivas del ADC a promediar.
 * @return Voltaje analógico promedio en la salida AO del sensor, expresado en voltios (V).
 */
// Devuelve el voltaje promedio en voltios
float lluvia_leer_voltaje(uint16_t muestras);

/**
 * @brief Calcula el porcentaje estimado de intensidad de lluvia o humedad en la superficie del sensor.
 *
 * @details Dado que el módulo MH-RD entrega un voltaje cercano a @c VREF cuando la placa está seca
 * y disminuye hacia 0 V al aumentar la conductividad por gotas de agua, la función invierte y
 * normaliza la lectura en el rango acotado de 0 % (completamente seco) a 100 % (totalmente mojado).
 *
 * @param[in] muestras Cantidad de conversiones consecutivas del ADC a promediar.
 * @return Porcentaje de humedad/lluvia comprendido entre @c 0.0f y @c 100.0f.
 */
// Devuelve la humedad/lluvia como porcentaje (0 = seco, 100 = mojado)
float lluvia_leer_porcentaje(uint16_t muestras);

#endif