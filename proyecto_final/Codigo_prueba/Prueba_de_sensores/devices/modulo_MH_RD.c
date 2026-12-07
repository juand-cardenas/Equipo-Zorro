#include "modulo_MH_RD.h"
#include "hardware/adc.h"
#include "pico/stdlib.h"
#include <stdint.h>

#define VREF     3.3f
#define ADC_MAX  4095.0f
//** Se usa ya que el pín ADC tiene 12 bits entonces 2^12=4095 valores diferentes**/

void lluvia_init(void) {
    adc_gpio_init(LLUVIA_GPIO);
}

float lluvia_leer_voltaje(uint16_t muestras) {
    adc_select_input(LLUVIA_CANAL);

    uint32_t suma = 0;
    for (uint16_t i = 0; i < muestras; i++) {
        suma += adc_read();
        sleep_us(200);
    }

    float lectura = suma / (float)muestras;
    return lectura * VREF / ADC_MAX;
}

float lluvia_leer_porcentaje(uint16_t muestras) {
    float voltaje = lluvia_leer_voltaje(muestras);

    // Seco = voltaje alto (~VREF), mojado = voltaje bajo (~0 V)
    float porcentaje = (1.0f - voltaje / VREF) * 100.0f;

    if (porcentaje < 0.0f)   porcentaje = 0.0f;
    if (porcentaje > 100.0f) porcentaje = 100.0f;
    return porcentaje;
}