/*
 * Veleta con AS5600 + Raspberry Pi Pico W
 *
 * Conexiones:
 *   AS5600 VCC -> 3V3 (pin 36)   (unir VDD3V3 con VDD5V en el módulo si hace falta)
 *   AS5600 GND -> GND
 *   AS5600 SDA -> GP4 (pin 6)
 *   AS5600 SCL -> GP5 (pin 7)
 *
 * Modos (ver MODO_CALIBRACION más abajo):
 *   1 = Calibración: muestra el ángulo crudo y el estado del imán
 *   0 = Normal: muestra la dirección del viento (promedio circular)
 *
 * LED de la Pico W (en ambos modos):
 *   Fijo      = imán a buena distancia
 *   Lento     = imán muy lejos
 *   Rápido    = imán muy cerca
 *   Apagado   = sin imán o sin comunicación con el sensor
 */

#include <stdio.h>
#include <math.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "hardware/i2c.h"

/* ================= CONFIGURACIÓN DEL USUARIO ================= */

#define MODO_CALIBRACION   0       // 1 = calibrar, 0 = modo normal

#define NORTH_OFFSET       93.4f    // ángulo crudo (°) cuando la veleta apunta al NORTE
#define INVERT_DIR         true   // true si el ángulo DISMINUYE al girar en sentido horario

#define NUM_SAMPLES        20      // muestras por promedio
#define SAMPLE_MS          100     // 20 x 100 ms = 2 s por lectura
#define HISTERESIS_DEG     4.0f    // evita que el punto cardinal parpadee en los bordes

/* ============================================================== */

#define I2C_PORT   i2c0
#define PIN_SDA    4
#define PIN_SCL    5

#define AS5600_ADDR     0x36
#define REG_STATUS      0x0B
#define REG_RAW_ANGLE   0x0C
#define REG_AGC         0x1A
#define REG_MAGNITUDE   0x1B

#define STATUS_MH  (1 << 3)  // imán muy fuerte (muy cerca)
#define STATUS_ML  (1 << 4)  // imán muy débil (muy lejos)
#define STATUS_MD  (1 << 5)  // imán detectado

static const char *PUNTOS[16] = {
    "N","NNE","NE","ENE","E","ESE","SE","SSE",
    "S","SSO","SO","OSO","O","ONO","NO","NNO"
};

typedef enum { IMAN_NINGUNO, IMAN_LEJOS, IMAN_CERCA, IMAN_OK, SENSOR_ERROR } estado_iman_t;

/* ---------- Comunicación con el AS5600 ---------- */

static int as5600_read(uint8_t reg, uint8_t *buf, size_t len) {
    int r = i2c_write_blocking(I2C_PORT, AS5600_ADDR, &reg, 1, true);
    if (r < 0) return r;
    return i2c_read_blocking(I2C_PORT, AS5600_ADDR, buf, len, false);
}

static bool leer_angulo(float *deg) {
    uint8_t ang[2];
    if (as5600_read(REG_RAW_ANGLE, ang, 2) < 0) return false;
    uint16_t raw = ((ang[0] & 0x0F) << 8) | ang[1];
    *deg = raw * 360.0f / 4096.0f;
    return true;
}

static estado_iman_t leer_estado(uint8_t *agc) {
    uint8_t status;
    if (as5600_read(REG_STATUS, &status, 1) < 0) return SENSOR_ERROR;
    as5600_read(REG_AGC, agc, 1);

    if (!(status & STATUS_MD)) return IMAN_NINGUNO;
    if (status & STATUS_ML)    return IMAN_LEJOS;
    if (status & STATUS_MH)    return IMAN_CERCA;
    return IMAN_OK;
}

static const char *texto_estado(estado_iman_t e) {
    switch (e) {
        case IMAN_OK:      return "IMAN OK";
        case IMAN_LEJOS:   return "IMAN MUY LEJOS (acercalo)";
        case IMAN_CERCA:   return "IMAN MUY CERCA (alejalo)";
        case IMAN_NINGUNO: return "SIN IMAN";
        default:           return "SENSOR NO RESPONDE";
    }
}

/* ---------- LED ---------- */

// 'tick' avanza cada 100 ms
static void actualizar_led(estado_iman_t e, uint32_t tick) {
    static bool led = false;
    switch (e) {
        case IMAN_OK:     led = true; break;
        case IMAN_LEJOS:  if (tick % 5 == 0) led = !led; break;  // lento
        case IMAN_CERCA:  if (tick % 1 == 0) led = !led; break;  // rápido
        default:          led = false; break;
    }
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, led);
}

/* ---------- Conversión a dirección del viento ---------- */

static float angulo_a_direccion(float raw_deg) {
    float d = INVERT_DIR ? -(raw_deg - NORTH_OFFSET) : (raw_deg - NORTH_OFFSET);
    d = fmodf(d, 360.0f);
    if (d < 0) d += 360.0f;
    return d;
}

static int indice_punto(float deg) {
    return (int)((deg + 11.25f) / 22.5f) % 16;
}

// Devuelve el punto cardinal con histéresis
static int punto_con_histeresis(float dir) {
    static int actual = -1;
    int nuevo = indice_punto(dir);

    if (actual < 0) {
        actual = nuevo;
    } else if (nuevo != actual) {
        float centro = actual * 22.5f;
        float diff = fabsf(dir - centro);
        if (diff > 180.0f) diff = 360.0f - diff;
        if (diff > 11.25f + HISTERESIS_DEG) actual = nuevo;
    }
    return actual;
}

/* ---------- Programa principal ---------- */

int main(void) {
    stdio_init_all();

    if (cyw43_arch_init()) {
        printf("Error iniciando cyw43 (LED)\n");
        return -1;
    }

    i2c_init(I2C_PORT, 400 * 1000);
    gpio_set_function(PIN_SDA, GPIO_FUNC_I2C);
    gpio_set_function(PIN_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(PIN_SDA);
    gpio_pull_up(PIN_SCL);

    sleep_ms(3000);  // tiempo para abrir el monitor serie

#if MODO_CALIBRACION
    printf("=== MODO CALIBRACION ===\n");
    printf("1) Revisa que diga IMAN OK (AGC cerca de 64 a 3.3 V)\n");
    printf("2) Apunta la cabeza de la veleta al NORTE real\n");
    printf("3) Anota el angulo crudo y ponlo en NORTH_OFFSET\n");
    printf("4) Gira la veleta en sentido horario: si el angulo baja, INVERT_DIR = true\n\n");

    uint32_t tick = 0;
    while (true) {
        uint8_t agc = 0;
        estado_iman_t est = leer_estado(&agc);
        actualizar_led(est, tick);

        if (tick % 3 == 0) {
            float raw;
            if (est != SENSOR_ERROR && leer_angulo(&raw)) {
                printf("Angulo crudo: %6.1f | AGC=%3u | %s\n", raw, agc, texto_estado(est));
            } else {
                printf("%s (revisa SDA/SCL/alimentacion)\n", texto_estado(est));
            }
        }
        tick++;
        sleep_ms(100);
    }

#else
    printf("=== VELETA - MODO NORMAL ===\n");
    printf("NORTH_OFFSET=%.1f  INVERT_DIR=%s\n\n", NORTH_OFFSET, INVERT_DIR ? "true" : "false");

    uint32_t tick = 0;
    while (true) {
        float sum_sin = 0, sum_cos = 0;
        int validas = 0;
        estado_iman_t est = SENSOR_ERROR;
        uint8_t agc = 0;

        for (int i = 0; i < NUM_SAMPLES; i++) {
            est = leer_estado(&agc);
            actualizar_led(est, tick++);

            float raw;
            if (est != SENSOR_ERROR && leer_angulo(&raw)) {
                float dir = angulo_a_direccion(raw);
                float rad = dir * (float)M_PI / 180.0f;
                sum_sin += sinf(rad);
                sum_cos += cosf(rad);
                validas++;
            }
            sleep_ms(SAMPLE_MS);
        }

        if (validas == 0) {
            printf("%s\n", texto_estado(est));
            continue;
        }

        // Promedio circular (evita el error del cruce 359° -> 0°)
        float dir_prom = atan2f(sum_sin, sum_cos) * 180.0f / (float)M_PI;
        if (dir_prom < 0) dir_prom += 360.0f;

        // 1 = viento muy constante, 0 = muy variable
        float R = sqrtf(sum_sin * sum_sin + sum_cos * sum_cos) / validas;

        int p = punto_con_histeresis(dir_prom);

        printf("Viento del %-3s | %6.1f° | estabilidad=%.2f | %s\n",
               PUNTOS[p], dir_prom, R, texto_estado(est));
    }
#endif
}