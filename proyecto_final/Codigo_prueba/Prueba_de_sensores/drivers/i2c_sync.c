/**
 * @file i2c_sync.c
 * @brief Implementación de las primitivas síncronas con timeout sobre el driver I2C por interrupciones.
 *
 * @details Gestiona la sincronización entre la rutina de interrupción I2C (@ref on_fin) y el
 * hilo principal mediante banderas volátiles y temporizadores del Pico SDK, garantizando
 * persistencia de memoria en transmisiones y fragmentación automática en lecturas largas.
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

#include "i2c_sync.h"
#include "I2C_driver.h"
#include "pico/stdlib.h"

/** @brief Tiempo máximo de espera por cada transacción individual I2C en microsegundos (50 ms). */
#define I2C_TIMEOUT_US   50000

/** @brief Longitud máxima en bytes por cada operación de lectura individual del driver I2C. */
#define I2C_MAX_LECTURA  15

/** @brief Longitud máxima en bytes soportada por el búfer interno de escritura síncrona. */
#define I2C_TX_MAX       16

/** @brief Bandera volátil activada por la ISR cuando concluye la transferencia I2C en curso. */
static volatile bool g_listo;

/** @brief Código de estado devuelto por la ISR al finalizar la transferencia I2C. */
static volatile i2c_drv_status_t g_resultado;

/** @brief Búfer estático persistente de transmisión leído por el driver durante la transacción. */
static uint8_t g_tx[I2C_TX_MAX];   // copia persistente: el driver la lee desde la ISR

/**
 * @brief Callback de finalización ejecutado dentro de la ISR del bus I2C.
 *
 * @param[in] st Estado final reportado por el driver I2C (@c I2C_DRV_OK o @c I2C_DRV_ERROR).
 */
static void on_fin(i2c_drv_status_t st) {   // corre en la ISR: solo banderas
    g_resultado = st;
    g_listo = true;
}

/**
 * @brief Espera activa acotada por tiempo hasta que la transferencia I2C actual finalice.
 *
 * @return true Si la transacción terminó antes de @ref I2C_TIMEOUT_US con @c I2C_DRV_OK.
 * @return false Si se alcanzó el tiempo límite o la transacción terminó en error.
 */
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