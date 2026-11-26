#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/adc.h"

#include "GUVA-S12SD.h"
#include "modulo_MH_RD.h"
#include "CA_BME280.h"
#include "I2C_driver.h"


int main() {
    stdio_init_all();
    while (!stdio_usb_connected()) sleep_ms(100);   // espera a que abras el monitor
    sleep_ms(500);

    adc_init();
    guva_init();
    lluvia_init();

    bool ok = bme280_init();
    printf("bme280_init: %s\n", ok ? "OK" : "FALLO");

    while (true) {
        float voltaje  = guva_leer_voltaje(16);
        float indiceUV = guva_leer_indice_uv(16);
        //**sensor de lluvia */

        float voltajeLluvia = lluvia_leer_voltaje(16);
        float lluvia = lluvia_leer_porcentaje(16);

        float t, h, p;

        printf("UV: %.3f | volyajeUV: %.3f| Lluvia: %.3f V (%.0f %%)\n",
           indiceUV,voltaje, voltajeLluvia, lluvia);

        if (bme280_leer(&t, &h, &p)) {
            printf("Temp: %.2f C | Hum: %.1f %% | Presion: %.1f hPa\n", t, h, p);
            printf("UV: %.3f | volyajeUV: %.3f| Lluvia: %.3f V (%.0f %%)\n",
            indiceUV,voltaje, voltajeLluvia, lluvia);

        } else {
             i2c_drv_stats_t s;
            i2c_drv_get_stats(i2c0, &s);
            printf("Error leyendo | errores=%lu | rechazos_busy=%lu | ocupado_ahora=%d\n",
            (unsigned long)s.error_count,
            (unsigned long)s.busy_drop_count,
            i2c_drv_is_busy(i2c0));
}

        sleep_ms(500);
    }
}