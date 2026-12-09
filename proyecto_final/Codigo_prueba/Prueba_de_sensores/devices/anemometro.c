/**
 * @file anemometro.c
 * @brief Implementación de la adquisición ADC, compensación de divisor resistivo y cálculo de viento.
 *
 * @details Realiza la lectura analógica de 12 bits del anemómetro en la Raspberry Pi Pico W,
 * convierte el voltaje compensado a velocidad lineal aplicando zona muerta de arranque,
 * promedia ráfagas en ventanas temporales y clasifica la velocidad según la escala Beaufort.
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

#include "anemometro.h"
#include "hardware/adc.h"
#include "pico/stdlib.h"

/** @brief Tensión de referencia analógica (ADC_VREF) de la Raspberry Pi Pico W en voltios. */
#define VREF            3.3f

/** @brief Valor máximo de conversión del ADC de 12 bits ($2^{12} - 1 = 4095$). */
#define ADC_MAX         4095.0f   // 12 bits: valores 0 a 4095

/** @brief Factor multiplicador para compensar la atenuación del divisor de tensión R1/R2. */
#define FACTOR_DIVISOR  ((ANEMO_R1_OHM + ANEMO_R2_OHM) / ANEMO_R2_OHM)

void anemometro_init(void) {
    adc_gpio_init(ANEMO_GPIO);
}

float anemometro_leer_voltaje(uint16_t muestras) {
    adc_select_input(ANEMO_CANAL);

    uint32_t suma = 0;
    for (uint16_t i = 0; i < muestras; i++) {
        suma += adc_read();
        sleep_us(50);
    }

    float lectura  = suma / (float)muestras;
    float v_pin    = lectura * VREF / ADC_MAX;
    return v_pin * FACTOR_DIVISOR;          // deshace el divisor: voltaje en el sensor
}

/**
 * @brief Convierte el voltaje real del sensor a velocidad en m/s aplicando el umbral de arranque.
 *
 * @param[in] v Voltaje compensado del sensor en voltios (V).
 * @return Velocidad instantánea del viento en m/s, o @c 0.0f si está por debajo de @ref ANEMO_ARRANQUE_MS.
 */
static float voltaje_a_velocidad(float v) {
    float vel = v * ANEMO_M_POR_VOLT;
    return (vel < ANEMO_ARRANQUE_MS) ? 0.0f : vel;   // zona muerta bajo el arranque
}

float anemometro_leer_velocidad(uint16_t ventana_ms, float *rafaga) {
    if (ventana_ms < 10) ventana_ms = 10;
    uint32_t n = ventana_ms / 10;           // una muestra cada 10 ms

    float suma = 0.0f, maximo = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        float v = voltaje_a_velocidad(anemometro_leer_voltaje(4));
        suma += v;
        if (v > maximo) maximo = v;
        sleep_ms(10);
    }

    if (rafaga) *rafaga = maximo;
    return suma / (float)n;
}

uint8_t anemometro_beaufort(float v) {
    // Límite superior (exclusivo) de cada nivel, de 0 a 11; desde 32.7 m/s es 12
    static const float lim[] = {0.3f, 1.6f, 3.4f, 5.5f, 8.0f, 10.8f,
                                13.9f, 17.2f, 20.8f, 24.5f, 28.5f, 32.7f};
    for (uint8_t i = 0; i < 12; i++) {
        if (v < lim[i]) return i;
    }
    return 12;
}