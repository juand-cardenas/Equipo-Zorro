/**
 * @file anemometro.h
 * @brief Interfaz del controlador de lectura para el sensor anemómetro analógico (0-5 V).
 *
 * @details Define los parámetros de hardware (pin GPIO, canal ADC, resistencias del divisor de
 * tensión y constante de sensibilidad) junto con las funciones públicas para adquirir el voltaje
 * real del sensor, calcular la velocidad media del viento, detectar ráfagas y clasificar la
 * intensidad en la escala de Beaufort.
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

#ifndef ANEMOMETRO_H
#define ANEMOMETRO_H

#include <stdint.h>

// Pin y canal ADC del anemómetro

/** @brief Pin GPIO de la Raspberry Pi Pico W conectado a la salida acondicionada del anemómetro (GP28 = ADC2). */
#define ANEMO_GPIO        28      // GP28 = ADC2

/** @brief Canal ADC correspondiente al pin @ref ANEMO_GPIO (canal = GPIO - 26). */
#define ANEMO_CANAL       2       // canal = GPIO - 26

// Divisor entre el cable azul y el pin: R1 arriba (hacia el azul), R2 abajo (a GND)
// AJUSTA con los valores reales que usaste

/** @brief Resistencia superior (en ohmios) del divisor de tensión entre la salida del sensor y el pin ADC. */
#define ANEMO_R1_OHM      5600.0f

/** @brief Resistencia inferior (en ohmios) del divisor de tensión conectada entre el pin ADC y GND. */
#define ANEMO_R2_OHM      10000.0f

// Modelo 0~60 m/s: velocidad = 12 * V   (modelo 0~30 m/s: 6 * V)

/** @brief Factor de conversión lineal del anemómetro en metros por segundo por voltio (m/s / V). */
#define ANEMO_M_POR_VOLT  12.0f

// Por debajo de la velocidad de arranque se reporta 0

/** @brief Umbral mínimo de velocidad (en m/s) por debajo del cual se considera calma (0.0 m/s). */
#define ANEMO_ARRANQUE_MS 0.3f

/**
 * @brief Inicializa el pin GPIO configurado como entrada analógica para el anemómetro.
 *
 * @note El módulo hardware @c adc_init() debe haber sido inicializado previamente en el sistema.
 */
void    anemometro_init(void);

/**
 * @brief Mide el voltaje real entregado por el sensor anemómetro (0 V a 5 V).
 *
 * @details Realiza un sobremuestreo en el canal ADC asignado y aplica el factor inverso del
 * divisor resistivo (@ref ANEMO_R1_OHM y @ref ANEMO_R2_OHM) para reconstruir la tensión original.
 *
 * @param[in] muestras Cantidad de lecturas ADC consecutivas a promediar.
 * @return Voltaje real del sensor en voltios (V).
 */
// Voltaje real de la salida del sensor (0 a 5 V), con el divisor ya compensado
float   anemometro_leer_voltaje(uint16_t muestras);

/**
 * @brief Calcula la velocidad media del viento y la ráfaga máxima durante una ventana de tiempo.
 *
 * @details Toma muestras cada 10 ms durante el intervalo indicado en @p ventana_ms, promedia
 * las velocidades instantáneas y registra el pico máximo si se proporciona el puntero @p rafaga.
 *
 * @param[in] ventana_ms Duración de la ventana de muestreo en milisegundos (mínimo 10 ms).
 * @param[out] rafaga Puntero opcional donde se almacena la velocidad máxima detectada (puede ser NULL).
 * @return Velocidad media del viento en metros por segundo (m/s).
 */
// Velocidad media (m/s) promediada durante ventana_ms.
// Si rafaga no es NULL, devuelve ahí la velocidad máxima de la ventana.
float   anemometro_leer_velocidad(uint16_t ventana_ms, float *rafaga);

/**
 * @brief Convierte una velocidad del viento en m/s a su grado equivalente en la escala de Beaufort.
 *
 * @param[in] velocidad_ms Velocidad del viento en metros por segundo (m/s).
 * @return Nivel entero de la escala de Beaufort comprendido entre 0 (calma) y 12 (huracán).
 */
// Nivel Beaufort (0 a 12) para una velocidad en m/s
uint8_t anemometro_beaufort(float velocidad_ms);

#endif