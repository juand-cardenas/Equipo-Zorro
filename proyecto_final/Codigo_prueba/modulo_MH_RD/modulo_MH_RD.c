#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "sensor.h"

#define MUESTRAS      16      // promedio de lecturas por medición
#define PERIODO_MS    1000    // tiempo entre mediciones

int main(void) {
    stdio_init_all();         // habilita printf por USB/UART
    sleep_ms(2000);           // tiempo para abrir el monitor serie

    adc_init();               // enciende el periférico ADC (obligatorio)
    lluvia_init();            // configura el GPIO del sensor de lluvia

    printf("Sensor de lluvia MH-RD iniciado\n");

    while (true) {
        float voltaje    = lluvia_leer_voltaje(MUESTRAS);
        float porcentaje = lluvia_leer_porcentaje(MUESTRAS);

        printf("Voltaje: %.3f V | Humedad: %.1f %%", voltaje, porcentaje);

        if (porcentaje < 10.0f) {
            printf(" | Estado: SECO\n");
        } else if (porcentaje < 50.0f) {
            printf(" | Estado: HUMEDO\n");
        } else {
            printf(" | Estado: LLUVIA\n");
        }

        sleep_ms(PERIODO_MS);
    }

    return 0;
}