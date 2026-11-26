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

#define INTERVALO_S         10     // cada cuánto despierta (prueba con 30; luego sube)
#define FORZAR_PONER_HORA   0      // 1 en la primera carga; luego 0 y vuelve a cargar
#define SUENO_PROFUNDO      0      // 0 = sueño ligero (USB sigue vivo), 1 = dormant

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

// ---------- Dormir hasta que el DS3231 baje la línea INT ----------

#if SUENO_PROFUNDO
  #include "pico/sleep.h"          // viene de pico-extras
  #include "hardware/clocks.h"
  #include "hardware/rosc.h"
  #include "hardware/structs/scb.h"
#endif

static void cb_gpio(uint gpio, uint32_t eventos) { (void)gpio; (void)eventos; }

static void dormir_hasta_alarma(void) {
#if SUENO_PROFUNDO
    stdio_flush();
    uint scb_orig    = scb_hw->scr;
    uint clock0_orig = clocks_hw->sleep_en0;
    uint clock1_orig = clocks_hw->sleep_en1;

    sleep_run_from_xosc();
    sleep_goto_dormant_until_pin(DS3231_INT_GPIO, true, false);  // flanco de bajada

    // Al despertar: restaurar relojes (receta del ejemplo hello_dormant)
    rosc_write(&rosc_hw->ctrl, ROSC_CTRL_ENABLE_BITS);
    scb_hw->scr = scb_orig;
    clocks_hw->sleep_en0 = clock0_orig;
    clocks_hw->sleep_en1 = clock1_orig;
    clocks_init();
    stdio_init_all();

    // Los periféricos dependen de los relojes que acabamos de reconfigurar
    i2c_set_baudrate(i2c0, 100 * 1000);
    adc_init();
#else
    gpio_set_irq_enabled_with_callback(DS3231_INT_GPIO, GPIO_IRQ_EDGE_FALL, true, &cb_gpio);

    uint32_t estado = save_and_disable_interrupts();
    while (gpio_get(DS3231_INT_GPIO)) {     // INT en alto = no hay alarma
        __wfi();                            // duerme hasta cualquier interrupción
    }
    restore_interrupts(estado);

    gpio_set_irq_enabled(DS3231_INT_GPIO, GPIO_IRQ_EDGE_FALL, false);
#endif
}

int main() {
    stdio_init_all();
    sleep_ms(2000);                          // tiempo para abrir el monitor serie

    adc_init();
    guva_init();
    lluvia_init();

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
        // 1) Marca de tiempo: primera cosa al despertar
        ds3231_fecha_t t = {0};
        bool hora_ok = ds3231_leer_fecha(&t);
        if (!hora_ok) printf("Error leyendo el DS3231 (registro sin hora)\n");

        // 2) Mediciones
        float indiceUV = guva_leer_indice_uv(16);
        float lluvia   = lluvia_leer_porcentaje(16);
        float temp, hum, pres;
        bool bme_ok = bme280_leer(&temp, &hum, &pres);

        // 3) Registro
        if (hora_ok) {
            printf("[%04u-%02u-%02u %02u:%02u:%02u] ",
                   t.anio, t.mes, t.dia, t.hora, t.min, t.seg);
        } else {
            printf("[SIN HORA] ");
        }
        printf("UV: %.2f | Lluvia: %.0f %%", indiceUV, lluvia);
        if (bme_ok) printf(" | T: %.2f C | H: %.1f %% | P: %.1f hPa\n", temp, hum, pres);
        else        printf(" | BME280: error\n");

        // 4) Programar el próximo despertar
        if (!hora_ok || !ds3231_programar_alarma(&t, INTERVALO_S)) {
            printf("No se pudo programar la alarma\n");
            sleep_ms(INTERVALO_S * 1000u);   // plan B para no quedar dormido para siempre
            continue;
        }

        // 5) Dormir hasta que el DS3231 baje INT
        dormir_hasta_alarma();
    }
}