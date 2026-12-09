#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "prueba.h"

#define MUESTRAS      16      // promedio de lecturas por medición
#define PERIODO_MS    1000    // tiempo entre mediciones

int main(void) {
    stdio_init_all();         // habilita printf por USB/UART
    sleep_ms(2000);           // tiempo para abrir el monitor serie

    adc_init();               // enciende el periférico ADC (obligatorio)
    guva_init();              // configura el GPIO del sensor GUVA

    printf("Sensor UV GUVA iniciado\n");

    while (true) {
        float voltaje  = guva_leer_voltaje(MUESTRAS);
        float indice_uv = guva_leer_indice_uv(MUESTRAS);

        printf("Voltaje: %.3f V | Indice UV: %.1f\n", voltaje, indice_uv);

        sleep_ms(PERIODO_MS);
    }

    return 0;
}