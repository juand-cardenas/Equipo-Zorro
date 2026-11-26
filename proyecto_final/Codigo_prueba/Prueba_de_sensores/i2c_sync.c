#include "i2c_sync.h"
#include "I2C_driver.h"
#include "pico/stdlib.h"

#define I2C_TIMEOUT_US   50000
#define I2C_MAX_LECTURA  15
#define I2C_TX_MAX       16

static volatile bool g_listo;
static volatile i2c_drv_status_t g_resultado;
static uint8_t g_tx[I2C_TX_MAX];   // copia persistente: el driver la lee desde la ISR

static void on_fin(i2c_drv_status_t st) {   // corre en la ISR: solo banderas
    g_resultado = st;
    g_listo = true;
}

static bool esperar_fin(void) {
    absolute_time_t limite = make_timeout_time_us(I2C_TIMEOUT_US);
    while (!g_listo) {
        if (time_reached(limite)) return false;
        tight_loop_contents();
    }
    return g_resultado == I2C_DRV_OK;
}

bool i2c_sync_write(i2c_inst_t *i2c, uint8_t addr, const uint8_t *datos, size_t len) {
    if (len == 0 || len > I2C_TX_MAX) return false;
    for (size_t i = 0; i < len; i++) g_tx[i] = datos[i];

    g_listo = false;
    if (i2c_drv_write(i2c, addr, g_tx, len, on_fin) != I2C_DRV_OK) return false;
    return esperar_fin();
}

bool i2c_sync_read_reg(i2c_inst_t *i2c, uint8_t addr, uint8_t reg, uint8_t *dest, size_t n) {
    while (n > 0) {
        uint8_t k = (n > I2C_MAX_LECTURA) ? I2C_MAX_LECTURA : (uint8_t)n;

        g_listo = false;
        if (i2c_drv_read_reg(i2c, addr, reg, dest, k, on_fin) != I2C_DRV_OK) return false;
        if (!esperar_fin()) return false;

        reg += k; dest += k; n -= k;
    }
    return true;
}