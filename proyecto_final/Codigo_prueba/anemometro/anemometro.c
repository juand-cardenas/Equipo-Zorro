#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "prueba.h"

#define VENTANA_MS    1000    // ventana de promediado de la velocidad
#define PERIODO_MS    0       // pausa extra entre ciclos (la ventana ya consume 1 s)

static const char *nombre_beaufort(uint8_t n) {
    static const char *nombres[] = {
        "Calma", "Ventolina", "Brisa muy debil", "Brisa debil",
        "Brisa moderada", "Brisa fresca", "Brisa fuerte", "Viento fuerte",
        "Temporal", "Temporal fuerte", "Temporal duro",
        "Temporal muy duro", "Huracan"
    };
    return (n <= 12) ? nombres[n] : "Desconocido";
}

int main(void) {
    stdio_init_all();         // habilita printf por USB/UART
    sleep_ms(2000);           // tiempo para abrir el monitor serie

    adc_init();               // enciende el periférico ADC (obligatorio)
    anemometro_init();        // configura el GPIO del anemómetro

    printf("Anemometro iniciado\n");

    while (true) {
        float rafaga = 0.0f;
        float velocidad = anemometro_leer_velocidad(VENTANA_MS, &rafaga);
        uint8_t beaufort = anemometro_beaufort(velocidad);

        printf("Viento: %.2f m/s (%.1f km/h) | Rafaga: %.2f m/s | Beaufort %u: %s\n",
               velocidad, velocidad * 3.6f, rafaga,
               beaufort, nombre_beaufort(beaufort));

        sleep_ms(PERIODO_MS);
    }

    return 0;
}