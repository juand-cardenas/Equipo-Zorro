#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/adc.h"

#include "GUVA-S12SD.h"
#include "modulo_MH_RD.h"
#include "CA_BME280.h"

int main() {
    stdio_init_all();
    sleep_ms(2000);

    adc_init();        // una sola vez para todo el ADC
    guva_init();       // prepara el pin de este sensor
    lluvia_init();
    
    if (!bme280_init()) {
        printf("Error: no se encontro el BME280 (revisa cables, pull-ups y direccion)\n");
    }

    while (true) {
        float voltaje  = guva_leer_voltaje(16);
        float indiceUV = guva_leer_indice_uv(16);
        //**sensor de lluvia */

        float voltajeLluvia = lluvia_leer_voltaje(16);
        float lluvia = lluvia_leer_porcentaje(16);

        float t, h, p;

        //printf("UV: %.3f | volyajeUV: %.3f| Lluvia: %.3f V (%.0f %%)\n",
          //     indiceUV,voltaje, voltajeLluvia, lluvia);

        if (bme280_leer(&t, &h, &p)) {
            printf("Temp: %.2f C | Hum: %.1f %% | Presion: %.1f hPa\n", t, h, p);
        } else {
            printf("Error leyendo el BME280\n");
        }

        sleep_ms(500);
    }
}