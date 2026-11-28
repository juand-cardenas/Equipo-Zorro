#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "hardware/sync.h"

#include "GUVA-S12SD.h"
#include "modulo_MH_RD.h"
#include "CA_BME280.h"
#include "I2C_driver.h"
#include "DS3231.h"
#include "anemometro.h"

#define INTERVALO_S         10     // cada cuánto despierta (debe ser mayor que lo que tardan las mediciones)
#define FORZAR_PONER_HORA   0      // 1 solo para poner el reloj en hora; luego 0 y vuelve a cargar

#define I2C_SDA   4
#define I2C_SCL   5

// ---------- Hora de compilación (solo para poner el reloj en hora) ----------

static ds3231_fecha_t fecha_de_compilacion(void) {
    static const char *meses = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char m[4] = {0};
    int d, y, hh, mm, ss;
    sscanf(__DATE__, "%3s %d %d", m, &d, &y);
    sscanf(__TIME__, "%d:%d:%d", &hh, &mm, &ss);

    ds3231_fecha_t f = {
        .anio = (uint16_t)y,
        .mes  = (uint8_t)((strstr(meses, m) - meses) / 3 + 1),
        .dia  = (uint8_t)d,
        .hora = (uint8_t)hh,
        .min  = (uint8_t)mm,
        .seg  = (uint8_t)ss
    };
    return f;
}

// ---------- Interrupción: solo avisa, no mide ----------

static volatile bool g_alarma = false;

// ISR: se ejecuta cuando el DS3231 baja la línea INT. Solo levanta la bandera.
static void cb_gpio(uint gpio, uint32_t eventos) {
    (void)gpio; (void)eventos;
    g_alarma = true;
}

// Duerme la CPU (WFI) hasta que la ISR levante la bandera.
static void dormir_hasta_alarma(void) {
    g_alarma = false;
    gpio_set_irq_enabled_with_callback(DS3231_INT_GPIO, GPIO_IRQ_EDGE_FALL, true, &cb_gpio);

    // Si INT ya estaba en 0, el flanco ocurrió antes de activar la IRQ: detéctalo por nivel
    if (!gpio_get(DS3231_INT_GPIO)) g_alarma = true;

    while (true) {
        uint32_t estado = save_and_disable_interrupts();
        if (g_alarma) {                  // revisar con IRQs deshabilitadas evita perder el aviso
            restore_interrupts(estado);
            break;
        }
        __wfi();                         // una IRQ pendiente lo despierta aunque esté enmascarada
        restore_interrupts(estado);      // aquí corre la ISR y levanta la bandera
    }

    gpio_set_irq_enabled(DS3231_INT_GPIO, GPIO_IRQ_EDGE_FALL, false);
}

int main() {
    stdio_init_all();
    sleep_ms(2000);                      // tiempo para abrir el monitor serie

    adc_init();
    guva_init();
    lluvia_init();
    anemometro_init();

    if (!i2c_drv_init(i2c0, I2C_SDA, I2C_SCL, 100 * 1000)) {
        printf("Error: no se pudo iniciar el bus I2C\n");
    }
    if (!bme280_init()) printf("Error: BME280 no responde\n");
    if (!ds3231_init()) printf("Error: DS3231 no responde\n");

    gpio_init(DS3231_INT_GPIO);
    gpio_set_dir(DS3231_INT_GPIO, GPIO_IN);
    gpio_pull_up(DS3231_INT_GPIO);

    if (FORZAR_PONER_HORA || ds3231_hora_perdida()) {
        ds3231_fecha_t f = fecha_de_compilacion();
        ds3231_set_fecha(&f);
        printf("Reloj puesto en hora: %04u-%02u-%02u %02u:%02u:%02u\n",
               f.anio, f.mes, f.dia, f.hora, f.min, f.seg);
    }

    while (true) {
        // 1) Marca de tiempo: primera cosa al despertar
        ds3231_fecha_t t = {0};
        bool hora_ok = ds3231_leer_fecha(&t);
        if (!hora_ok) printf("Error leyendo el DS3231 (registro sin hora)\n");

        // 2) Mediciones (polling: se leen los sensores uno tras otro)
        float indiceUV = guva_leer_indice_uv(16);
        float lluvia   = lluvia_leer_porcentaje(16);
        float temp, hum, pres;
        float rafaga;
        float viento = anemometro_leer_velocidad(3000, &rafaga);   // promedio de 3 s
        bool bme_ok = bme280_leer(&temp, &hum, &pres);

        // 3) Registro
        if (hora_ok) {
            printf("[%04u-%02u-%02u %02u:%02u:%02u] ",
                   t.anio, t.mes, t.dia, t.hora, t.min, t.seg);
        } else {
            printf("[SIN HORA] ");
        }
        printf("UV: %.2f | Lluvia: %.0f %%", indiceUV, lluvia);
        printf("Viento: %.1f m/s (rafaga %.1f) | Beaufort %u\n",
               viento, rafaga, anemometro_beaufort(viento));
        if (bme_ok) printf(" | T: %.2f C | H: %.1f %% | P: %.1f hPa\n", temp, hum, pres);
        else        printf(" | BME280: error\n");

        // 4) Programar el próximo despertar
        if (!hora_ok || !ds3231_programar_alarma(&t, INTERVALO_S)) {
            printf("No se pudo programar la alarma\n");
            sleep_ms(INTERVALO_S * 1000u);   // plan B para no quedar dormido para siempre
            continue;
        }

        // 5) Dormir hasta que el DS3231 avise por INT
        dormir_hasta_alarma();
    }
}