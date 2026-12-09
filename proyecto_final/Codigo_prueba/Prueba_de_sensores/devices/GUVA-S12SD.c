/**
 * @file GUVA-S12SD.c
 * @brief Implementación de la adquisición analógica ADC y cálculo del índice UV para el sensor GUVA-S12SD.
 *
 * @details Selecciona el canal ADC correspondiente, toma una ráfaga de muestras espaciadas cada
 * 200 µs para reducir ruido de alta frecuencia, escala la conversión de 12 bits a voltios y
 * transforma la tensión resultante en el índice UV equivalente.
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

#include "GUVA-S12SD.h"
#include "hardware/adc.h"
#include "pico/stdlib.h"
#include <stdint.h>

/** @brief Tensión de referencia analógica (ADC_VREF) de la Raspberry Pi Pico W en voltios. */
#define VREF     3.3f

/** @brief Resolución máxima del conversor ADC de 12 bits ($2^{12} - 1 = 4095$). */
#define ADC_MAX  4095.0f
//** Se usa ya que el pín ADC tiene 12 bits entonces 2^12=4095 valores diferentes**/

void guva_init(void) {
    adc_gpio_init(GUVA_GPIO);
}

float guva_leer_voltaje(uint16_t muestras) {
    adc_select_input(GUVA_CANAL);   // se selecciona aquí por si hay otros sensores en otros canales

    uint32_t suma = 0;
    for (uint16_t i = 0; i < muestras; i++) {
        suma += adc_read();
        sleep_us(200);
    }

    float lectura = suma / (float)muestras;
    return lectura * VREF / ADC_MAX;
}

float guva_leer_indice_uv(uint16_t muestras) {
    float voltaje = guva_leer_voltaje(muestras);
    return voltaje / 0.1f;          // ~0.1 V por cada punto de índice UV
}