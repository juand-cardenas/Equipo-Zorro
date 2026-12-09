/**
 * @file main.c
 * @brief Punto de entrada y bucle principal de adquisición, almacenamiento y telemetría de la estación meteorológica.
 *
 * @details Coordina la inicialización de periféricos (ADC, GPIO, I2C0 por interrupciones, SPI/microSD y Wi-Fi),
 * ejecuta el ciclo periódico de muestreo de sensores meteorológicos (radiación UV GUVA-S12SD, lluvia MH-RD,
 * anemómetro, veleta magnética AS5600 y sensor ambiental BME280), registra los datos en tarjeta microSD
 * mediante FatFs, los transmite en formato JSON hacia un servidor Node-RED por HTTP POST y gestiona el
 * reposo de bajo consumo (@c __wfi()) sincronizado con la alarma hardware del RTC DS3231.
 *
 * @project Meteoro (Estación Meteorológica)
 * @course Electrónica Digital III
 * @institution Facultad de Ingeniería - Programa de Ingeniería Electrónica, Universidad de Antioquia
 * @date 9 de septiembre de 2026
 * @authors
 * - Juan Diego Carrera Quintero
 * - Daniel Eduardo Lopez Rodriguez
 * - Juan David Cardenas Lozano
 * - Brahiam Gomez Murillo
 */

#include <math.h>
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
#include "veleta.h"          // Módulo AS5600
#include "logger_sd.h"       // Módulo microSD (FatFs)
#include "wifi_nodered.h"    // Módulo Wi-Fi + Portal Cautivo + HTTP POST

/** @brief Período nominal de muestreo en segundos entre ciclos consecutivos de adquisición (debe superar el tiempo de medición + SD + Wi-Fi). */
#define INTERVALO_S         10     // Cada cuánto despierta (> medición + SD + envío)

/** @brief Bandera de compilación para forzar la sincronización inicial del RTC con la fecha/hora de compilación (@c 1 = forzar, @c 0 = solo si @c OSF está activo). */
#define FORZAR_PONER_HORA   0      // 1 solo para poner el reloj en hora; luego 0 y vuelve a cargar

/** @brief Pin GPIO de la Raspberry Pi Pico W asignado a la línea de datos SDA del bus @c i2c0. */
#define I2C_SDA             4

/** @brief Pin GPIO de la Raspberry Pi Pico W asignado a la línea de reloj SCL del bus @c i2c0. */
#define I2C_SCL             5

// --- CONFIGURACIÓN DEL SERVIDOR NODE-RED ---
// Cambia esto por la IP pública o dominio de tu servidor Node-RED

/** @brief Nombre de dominio o dirección IP del servidor destino que aloja el flujo Node-RED. */
#define NODERED_HOST        "tu-servidor-nodered.com"

/** @brief Puerto TCP del servicio HTTP de Node-RED. */
#define NODERED_PORT        1880

/** @brief Ruta del endpoint HTTP POST en Node-RED donde se publican las tramas JSON meteorológicas. */
#define NODERED_PATH        "/meteo"

// ---------- Utilidades ----------

/**
 * @brief Obtiene la fecha y hora de compilación del firmware a partir de las macros estándar @c __DATE__ y @c __TIME__.
 *
 * @return Estructura @ref DS3231_Reloj_fecha_t inicializada con la marca temporal de compilación.
 */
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

/**
 * @brief Convierte un ángulo azimutal en grados [0°, 360°) al rumbo cardinal de 8 direcciones.
 *
 * @param[in] deg Dirección del viento en grados respecto al Norte geográfico.
 * @return Cadena constante con la abreviatura del punto cardinal ("N", "NE", "E", "SE", "S", "SO", "O" o "NO").
 */
static const char *grados_a_cardinal(float deg) {
    static const char *dirs[8] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"};
    while (deg < 0.0f)    deg += 360.0f;
    while (deg >= 360.0f) deg -= 360.0f;
    uint8_t idx = (uint8_t)((deg + 22.5f) / 45.0f) & 7u;
    return dirs[idx];
}

/**
 * @brief Serializa una muestra meteorológica completa (@ref registro_meteo_t) en una cadena JSON válida para Node-RED.
 *
 * @details Formatea cada campo validando banderas de estado (@c hora_ok, @c veleta_ok, @c bme_ok) y finitud
 * de punto flotante (@c isfinite()), sustituyendo por @c null cualquier magnitud inválida o no disponible.
 *
 * @param[in]  reg      Puntero al registro meteorológico con las mediciones adquiridas.
 * @param[out] buf      Búfer de destino donde se escribirá el objeto JSON terminado en carácter nulo.
 * @param[in]  buf_size Tamaño máximo en bytes del búfer @p buf.
 * @return true Si el JSON se generó completamente sin truncamiento dentro de @p buf_size.
 * @return false Si ocurrió un error de formato o el búfer resultó insuficiente.
 */
// Serializa exactamente los datos de registro_meteo_t a JSON válido para Node-RED
static bool construir_json_meteo(const registro_meteo_t *reg, char *buf, size_t buf_size) {
    char ts_str[32];
    if (reg->hora_ok) {
        snprintf(ts_str, sizeof(ts_str), "\"%04u-%02u-%02u %02u:%02u:%02u\"",
                 reg->fecha.anio, reg->fecha.mes, reg->fecha.dia,
                 reg->fecha.hora, reg->fecha.min, reg->fecha.seg);
    } else {
        snprintf(ts_str, sizeof(ts_str), "null");
    }

    char dir_deg_str[16], dir_card_str[16];
    if (reg->veleta_ok && isfinite(reg->direccion_deg)) {
        snprintf(dir_deg_str, sizeof(dir_deg_str), "%.1f", reg->direccion_deg);
        snprintf(dir_card_str, sizeof(dir_card_str), "\"%s\"", reg->direccion_cardinal);
    } else {
        snprintf(dir_deg_str, sizeof(dir_deg_str), "null");
        snprintf(dir_card_str, sizeof(dir_card_str), "null");
    }

    char temp_str[16], hum_str[16], pres_str[16];
    if (reg->bme_ok && isfinite(reg->temp_c) && isfinite(reg->hum_pct) && isfinite(reg->pres_hpa)) {
        snprintf(temp_str, sizeof(temp_str), "%.2f", reg->temp_c);
        snprintf(hum_str, sizeof(hum_str), "%.1f", reg->hum_pct);
        snprintf(pres_str, sizeof(pres_str), "%.1f", reg->pres_hpa);
    } else {
        snprintf(temp_str, sizeof(temp_str), "null");
        snprintf(hum_str, sizeof(hum_str), "null");
        snprintf(pres_str, sizeof(pres_str), "null");
    }

    float uv     = isfinite(reg->indice_uv)  ? reg->indice_uv  : 0.0f;
    float lluvia = isfinite(reg->lluvia_pct) ? reg->lluvia_pct : 0.0f;
    float viento = isfinite(reg->viento_ms)  ? reg->viento_ms  : 0.0f;
    float rafaga = isfinite(reg->rafaga_ms)  ? reg->rafaga_ms  : 0.0f;

    int n = snprintf(buf, buf_size,
        "{"
        "\"timestamp\":%s,"
        "\"indice_uv\":%.2f,"
        "\"lluvia_pct\":%.0f,"
        "\"viento_ms\":%.1f,"
        "\"rafaga_ms\":%.1f,"
        "\"beaufort\":%u,"
        "\"direccion_deg\":%s,"
        "\"direccion_cardinal\":%s,"
        "\"temp_c\":%s,"
        "\"hum_pct\":%s,"
        "\"pres_hpa\":%s"
        "}",
        ts_str,
        uv, lluvia, viento, rafaga, (unsigned)reg->beaufort,
        dir_deg_str, dir_card_str,
        temp_str, hum_str, pres_str);

    return (n > 0 && (size_t)n < buf_size);
}

/**
 * @brief Ejecuta una lectura completa del sensor angular AS5600 esperando la interrupción I2C mediante @c __wfi().
 *
 * @details Dispara la transacción no bloqueante con @ref as5600_trigger_read, suspende el núcleo con
 * la instrucción ARM @c __wfi() hasta que la ISR I2C complete la trama (aplicando un timeout de 5 ms)
 * y extrae el ángulo calibrado verificando que el campo magnético del imán esté en rango óptimo.
 *
 * @param[in,out] dev     Puntero a la instancia del sensor @ref as5600_t.
 * @param[out]    dir_deg Puntero donde se almacenará la dirección del viento en grados [0.0°, 360.0°).
 * @return true Si la lectura I2C finalizó con éxito y el imán fue detectado en rango (@c magnet_ok == true).
 * @return false Si ocurrió error en el bus I2C, venció el tiempo de espera o el imán está fuera de rango.
 */
// Dispara la lectura asíncrona del AS5600 y espera con __wfi() a que termine la ISR I2C
static bool leer_veleta(as5600_t *dev, float *dir_deg) {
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
            as5600_abort_read(dev);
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

/** @brief Bandera volátil activada por la ISR del pin GPIO cuando dispara la alarma del RTC DS3231. */
static volatile bool g_alarma = false;

/**
 * @brief Rutina de callback de interrupción externa GPIO para la señal @c INT/SQW del DS3231.
 *
 * @param[in] gpio    Número de pin GPIO que disparó la interrupción (no utilizado).
 * @param[in] eventos Máscara de eventos de flanco detectados (no utilizado).
 */
static void cb_gpio(uint gpio, uint32_t eventos) {
    (void)gpio; (void)eventos;
    g_alarma = true;
}

/**
 * @brief Pone el microcontrolador en estado de reposo (@c __wfi()) hasta el flanco de bajada de la alarma del RTC.
 *
 * @details Habilita la interrupción por flanco de bajada en @ref DS3231_Reloj_INT_GPIO, comprueba si la línea
 * ya se encontraba en nivel bajo para evitar condiciones de carrera y entra en un bucle atómico con @c __wfi()
 * hasta que @ref cb_gpio active @ref g_alarma.
 */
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

/**
 * @brief Función principal del firmware de la estación meteorológica Meteoro.
 *
 * @details Ejecuta la secuencia de arranque de hardware y subsistemas, sincroniza el reloj DS3231 si es
 * necesario, establece la conectividad Wi-Fi (o inicia el portal cautivo de configuración) y entra en el
 * lazo infinito de adquisición, almacenamiento en microSD, envío HTTP POST a Node-RED, diagnóstico por
 * puerto serie y suspensión sincronizada por alarma RTC cada @ref INTERVALO_S segundos.
 *
 * @return int Código de salida estándar (nunca retorna en operación normal).
 */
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

    as5600_t veleta;
    as5600_init(&veleta, i2c0, 0.0f);
    float dir_test = 0.0f;
    if (!leer_veleta(&veleta, &dir_test)) {
        printf("Error: Veleta (AS5600) no responde o iman fuera de rango\n");
    }

    // Memoria microSD (FatFs)
    bool sd_ok = logger_sd_init();
    if (!sd_ok) {
        printf("Aviso: microSD no montada (solo salida por serie y Wi-Fi)\n");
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

    // Inicializar Wi-Fi y conectar (si no hay red válida, levanta Portal Cautivo y reinicia)
    bool wifi_ok = wifi_nodered_init(NODERED_HOST, NODERED_PORT, NODERED_PATH);
    if (!wifi_ok) {
        printf("Aviso: Wi-Fi no disponible (continuando solo con microSD y serie)\n");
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
        bool veleta_ok = leer_veleta(&veleta, &dir_deg);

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

        // 4) Enviar los mismos datos a Node-RED después de guardar en la microSD
        bool enviado_ok = false;
        if (wifi_ok) {
            char json_payload[384];
            if (construir_json_meteo(&reg, json_payload, sizeof(json_payload))) {
                enviado_ok = wifi_nodered_send_json(json_payload);
            }
        }

        // 5) Salida por monitor serie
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

        printf(" | SD: %s | NodeRED: %s\n",
               sd_ok ? (guardado_ok ? "OK" : "ERR") : "NO",
               wifi_ok ? (enviado_ok ? "OK" : "ERR") : "NO");

        // 6) Programar el próximo despertar alineado al reloj actual
        DS3231_Reloj_fecha_t t_ahora = {0};
        if (!DS3231_Reloj_leer_fecha(&t_ahora)) {
            printf("No se pudo leer hora actual para alarma\n");
            sleep_ms(INTERVALO_S * 1000u);
            continue;
        }

        uint32_t segs_dia = (uint32_t)t_ahora.hora * 3600u +
                            (uint32_t)t_ahora.min  * 60u +
                            (uint32_t)t_ahora.seg;
        uint32_t espera_s = INTERVALO_S - (segs_dia % INTERVALO_S);
        if (espera_s < 2u) {
            espera_s += INTERVALO_S;
        }

        if (!DS3231_Reloj_programar_alarma(&t_ahora, espera_s)) {
            printf("No se pudo programar la alarma\n");
            sleep_ms(INTERVALO_S * 1000u);
            continue;
        }

        // 7) Dormir hasta que el DS3231_Reloj avise por INT
        dormir_hasta_alarma();
    }
}