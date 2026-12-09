#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "hardware/sync.h"

#include "GUVA-S12SD.h"
#include "modulo_MH_RD.h"
#include "CA_BME280_temp_hume.h"
#include "I2C_driver.h"
#include "DS3231_Reloj.h"
#include "anemometro.h"
#include "veleta.h"          // <--- Módulo AS5600
#include "logger_sd.h"       // <--- Módulo microSD (FatFs)

#define INTERVALO_S         10     // cada cuánto despierta (> tiempo total de medición + escritura SD)
#define FORZAR_PONER_HORA   0      // 1 solo para poner el reloj en hora; luego 0 y vuelve a cargar

#define I2C_SDA   4
#define I2C_SCL   5

// ---------- Utilidades ----------

static DS3231_Reloj_fecha_t fecha_de_compilacion(void) {
    static const char *meses = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char m[4] = {0};
    int d, y, hh, mm, ss;
    sscanf(__DATE__, "%3s %d %d", m, &d, &y);
    sscanf(__TIME__, "%d:%d:%d", &hh, &mm, &ss);

    DS3231_Reloj_fecha_t f = {
        .anio = (uint16_t)y,
        .mes  = (uint8_t)((strstr(meses, m) - meses) / 3 + 1),
        .dia  = (uint8_t)d,
        .hora = (uint8_t)hh,
        .min  = (uint8_t)mm,
        .seg  = (uint8_t)ss
    };
    return f;
}

static const char *grados_a_cardinal(float deg) {
    static const char *dirs[8] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"};
    while (deg < 0.0f)    deg += 360.0f;
    while (deg >= 360.0f) deg -= 360.0f;
    uint8_t idx = (uint8_t)((deg + 22.5f) / 45.0f) & 7u;
    return dirs[idx];
}

// Dispara la lectura asíncrona del AS5600 y espera con __wfi() a que termine la ISR I2C
static bool leer_veleta(as5600_t *dev, float *dir_deg) { // <--- Función puente para tu módulo
    if (as5600_trigger_read(dev) != I2C_DRV_OK) {
        return false;
    }

    uint32_t t0 = time_us_32();
    while (true) {
        uint32_t estado = save_and_disable_interrupts();
        if (!dev->pending) {
            restore_interrupts(estado);
            break;
        }
        if ((time_us_32() - t0) > 5000u) { // Timeout de 5 ms
            restore_interrupts(estado);
            as5600_abort_read(dev);       // <--- Libera el módulo para el próximo ciclo
            return false;
        }
        __wfi();
        restore_interrupts(estado);
    }

    bool mag_ok = false;
    bool ok = as5600_get_sample(dev, dir_deg, &mag_ok);
    return ok && mag_ok;
}

// ---------- Interrupción: solo avisa, no mide ----------

static volatile bool g_alarma = false;

static void cb_gpio(uint gpio, uint32_t eventos) {
    (void)gpio; (void)eventos;
    g_alarma = true;
}

static void dormir_hasta_alarma(void) {
    g_alarma = false;
    gpio_set_irq_enabled_with_callback(DS3231_Reloj_INT_GPIO, GPIO_IRQ_EDGE_FALL, true, &cb_gpio);

    if (!gpio_get(DS3231_Reloj_INT_GPIO)) g_alarma = true;

    while (true) {
        uint32_t estado = save_and_disable_interrupts();
        if (g_alarma) {
            restore_interrupts(estado);
            break;
        }
        __wfi();
        restore_interrupts(estado);
    }

    gpio_set_irq_enabled(DS3231_Reloj_INT_GPIO, GPIO_IRQ_EDGE_FALL, false);
}

int main(void) {
    stdio_init_all();
    sleep_ms(2000);

    // Sensores analógicos y digitales
    adc_init();
    guva_init();
    lluvia_init();
    anemometro_init();

    // Bus I2C y dispositivos (BME280, DS3231_Reloj, AS5600)
    if (!i2c_drv_init(i2c0, I2C_SDA, I2C_SCL, 100 * 1000)) {
        printf("Error: no se pudo iniciar el bus I2C\n");
    }
    if (!bme280_init()) printf("Error: BME280 no responde\n");
    if (!DS3231_Reloj_init()) printf("Error: DS3231_Reloj no responde\n");

    as5600_t veleta;                                        // <--- Instancia de tu estructura
    as5600_init(&veleta, i2c0, 0.0f);                       // <--- Inicialización de tu módulo (0.0f = offset Norte)
    float dir_test = 0.0f;
    if (!leer_veleta(&veleta, &dir_test)) {                 // <--- Verificación inicial
        printf("Error: Veleta (AS5600) no responde o iman fuera de rango\n");
    }

    // Memoria microSD (FatFs)
    bool sd_ok = logger_sd_init();
    if (!sd_ok) {
        printf("Aviso: microSD no montada (solo salida por serie)\n");
    }

    // Pin de alarma del DS3231_Reloj
    gpio_init(DS3231_Reloj_INT_GPIO);
    gpio_set_dir(DS3231_Reloj_INT_GPIO, GPIO_IN);
    gpio_pull_up(DS3231_Reloj_INT_GPIO);

    if (FORZAR_PONER_HORA || DS3231_Reloj_hora_perdida()) {
        DS3231_Reloj_fecha_t f = fecha_de_compilacion();
        DS3231_Reloj_set_fecha(&f);
        printf("Reloj puesto en hora: %04u-%02u-%02u %02u:%02u:%02u\n",
               f.anio, f.mes, f.dia, f.hora, f.min, f.seg);
    }

    while (true) {
        // 1) Marca de tiempo al despertar
        DS3231_Reloj_fecha_t t = {0};
        bool hora_ok = DS3231_Reloj_leer_fecha(&t);
        if (!hora_ok) printf("Error leyendo el DS3231_Reloj (registro sin hora)\n");

        // 2) Mediciones
        float indiceUV = guva_leer_indice_uv(16);
        float lluvia   = lluvia_leer_porcentaje(16);

        float rafaga = 0.0f;
        float viento = anemometro_leer_velocidad(3000, &rafaga);

        float dir_deg = 0.0f;
        bool veleta_ok = leer_veleta(&veleta, &dir_deg);    // <--- Lectura con tu módulo AS5600

        float temp = 0.0f, hum = 0.0f, pres = 0.0f;
        bool bme_ok = bme280_leer(&temp, &hum, &pres);

        // 3) Empaquetar registro y guardar en microSD
        registro_meteo_t reg = {
            .fecha              = t,
            .hora_ok            = hora_ok,
            .indice_uv          = indiceUV,
            .lluvia_pct         = lluvia,
            .viento_ms          = viento,
            .rafaga_ms          = rafaga,
            .beaufort           = anemometro_beaufort(viento),
            .veleta_ok          = veleta_ok,
            .direccion_deg      = dir_deg,
            .direccion_cardinal = veleta_ok ? grados_a_cardinal(dir_deg) : "",
            .bme_ok             = bme_ok,
            .temp_c             = temp,
            .hum_pct            = hum,
            .pres_hpa           = pres
        };

        bool guardado_ok = sd_ok ? logger_sd_guardar(&reg) : false;

        // 4) Salida por monitor serie
        if (hora_ok) {
            printf("[%04u-%02u-%02u %02u:%02u:%02u] ",
                   t.anio, t.mes, t.dia, t.hora, t.min, t.seg);
        } else {
            printf("[SIN HORA] ");
        }

        printf("UV: %.2f | Lluvia: %.0f %% | Viento: %.1f m/s (rafaga %.1f, Bft %u)",
               indiceUV, lluvia, viento, rafaga, reg.beaufort);

        if (veleta_ok) printf(" | Dir: %.1f deg (%s)", dir_deg, reg.direccion_cardinal);
        else           printf(" | Dir: error");

        if (bme_ok)    printf(" | T: %.2f C | H: %.1f %% | P: %.1f hPa", temp, hum, pres);
        else           printf(" | BME280: error");

        printf(" | SD: %s\n", sd_ok ? (guardado_ok ? "OK" : "ERR") : "NO");

        // 5) Programar el próximo despertar alineado al reloj actual
        DS3231_Reloj_fecha_t t_ahora = {0};
        if (!DS3231_Reloj_leer_fecha(&t_ahora)) {
            printf("No se pudo leer hora actual para alarma\n");
            sleep_ms(INTERVALO_S * 1000u);
            continue;
        }

        /* Calcula los segundos que faltan hasta el siguiente múltiplo de INTERVALO_S
        (si justo cayó en el segundo exacto, espera INTERVALO_S completo) */
        uint32_t segs_dia = (uint32_t)t_ahora.hora * 3600u +
                            (uint32_t)t_ahora.min  * 60u +
                            (uint32_t)t_ahora.seg;
        uint32_t espera_s = INTERVALO_S - (segs_dia % INTERVALO_S);
        if (espera_s < 2u) {
            /* Margen mínimo de seguridad de 2 s para programar el chip antes de que llegue la hora */
            espera_s += INTERVALO_S;
        }

        if (!DS3231_Reloj_programar_alarma(&t_ahora, espera_s)) {
            printf("No se pudo programar la alarma\n");
            sleep_ms(INTERVALO_S * 1000u);
            continue;
        }

        // 6) Dormir hasta que el DS3231_Reloj avise por INT
        dormir_hasta_alarma();
    }
}