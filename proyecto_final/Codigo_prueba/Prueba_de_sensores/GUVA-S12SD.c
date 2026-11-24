#include "GUVA-S12SD.h"
#include "hardware/adc.h"
#include "pico/stdlib.h"
#include <stdint.h>

#define VREF     3.3f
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