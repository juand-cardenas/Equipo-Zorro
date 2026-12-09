#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "I2C_driver.h"
#include "bme280.h"

#define I2C_PORT i2c0
#define SDA_PIN  4
#define SCL_PIN  5

int main(void) {
    stdio_init_all();

    bool led_ok = (cyw43_arch_init() == 0);
    bool led_state = true;

    /* 100 kHz para mantener estabilidad en el cable de 1 metro */
    if (!i2c_drv_init(I2C_PORT, SDA_PIN, SCL_PIN, 100000)) {
        while (true) tight_loop_contents();
    }

    if (!bme280_init(I2C_PORT, BME280_ADDR_PRIMARY)) {
        while (true) {
            if (led_ok) {
                led_state = !led_state;
                cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, led_state);
            }
            sleep_ms(200); /* Parpadeo rápido = error de sensor */
        }
    }

    sleep_ms(50); /* Deja estabilizar el filtro interno antes de la 1ra lectura */
    bme280_data_t datos;

    while (true) {
        if (led_ok) {
            led_state = !led_state;
            cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, led_state);
        }

        if (bme280_read(I2C_PORT, BME280_ADDR_PRIMARY, &datos)) {
            printf("Temp: %.2f C | Presion: %.2f hPa | Humedad: %.2f %%\n",
                   datos.temperature_c, datos.pressure_hpa, datos.humidity_pct);
        } else {
            printf("[ERROR] Fallo lectura del sensor\n");
        }
        sleep_ms(1000); /* Parpadeo lento (1s) = funcionando bien */
    }
}