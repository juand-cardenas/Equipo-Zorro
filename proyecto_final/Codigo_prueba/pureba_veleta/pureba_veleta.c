#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "hardware/i2c.h"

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

static int as5600_read(uint8_t reg, uint8_t *buf, size_t len) {
    int r = i2c_write_blocking(I2C_PORT, AS5600_ADDR, &reg, 1, true);
    if (r < 0) return r;
    r = i2c_read_blocking(I2C_PORT, AS5600_ADDR, buf, len, false);
    return r;
}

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

    sleep_ms(2000); // tiempo para abrir el monitor serie

    uint32_t tick = 0;
    bool led = false;

    while (true) {
        uint8_t status = 0, agc = 0, mag[2] = {0}, ang[2] = {0};

        if (as5600_read(REG_STATUS, &status, 1) < 0) {
            printf("No se detecta el AS5600 (revisa SDA/SCL/alimentación)\n");
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
            sleep_ms(500);
            continue;
        }

        as5600_read(REG_AGC, &agc, 1);
        as5600_read(REG_MAGNITUDE, mag, 2);
        as5600_read(REG_RAW_ANGLE, ang, 2);

        uint16_t magnitude = ((mag[0] & 0x0F) << 8) | mag[1];
        uint16_t raw_angle = ((ang[0] & 0x0F) << 8) | ang[1];
        float grados = raw_angle * 360.0f / 4096.0f;

        const char *estado;
        uint32_t blink_period; // en ticks de 100 ms; 0 = LED fijo, UINT32_MAX = apagado

        if (!(status & STATUS_MD)) {
            estado = "SIN IMAN DETECTADO";
            blink_period = UINT32_MAX;
        } else if (status & STATUS_ML) {
            estado = "MUY LEJOS (campo debil) -> acerca el iman";
            blink_period = 5;   // parpadeo lento
        } else if (status & STATUS_MH) {
            estado = "MUY CERCA (campo fuerte) -> aleja el iman";
            blink_period = 1;   // parpadeo rapido
        } else {
            estado = "DISTANCIA OK";
            blink_period = 0;   // LED fijo
        }

        // LED: fijo = OK, lento = lejos, rapido = cerca, apagado = sin iman
        if (blink_period == 0) led = true;
        else if (blink_period == UINT32_MAX) led = false;
        else if (tick % blink_period == 0) led = !led;
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, led);

        // Imprime ~5 veces por segundo
        if (tick % 2 == 0) {
            printf("[%s] | AGC=%3u | Magnitud=%4u | Angulo=%6.2f°\n",
                   estado, agc, magnitude, grados);
        }

        tick++;
        sleep_ms(100);
    }
}