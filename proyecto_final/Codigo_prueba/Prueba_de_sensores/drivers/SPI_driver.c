/**
 * @file SPI_driver.c
 * @brief Implementación del driver maestro SPI no bloqueante dirigido por interrupciones para RP2040.
 *
 * @details Gestiona los periféricos ARM PrimeCell SSP (PL022) correspondientes a @c spi0 y @c spi1
 * utilizando sus FIFOs de hardware de 8 entradas y las interrupciones @c TXIM, @c RXIM, @c RTIM
 * y @c RORIM. Limita los bytes en vuelo a la profundidad de la FIFO para garantizar ausencia
 * de desbordamientos de recepción en transferencias largas.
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

#include "SPI_driver.h"
#include <string.h>
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/regs/spi.h"
#include "hardware/structs/spi.h"
#include "hardware/sync.h"
#include "hardware/timer.h"

/** @brief Profundidad física (en tramas de 8 bits) de las FIFOs TX y RX del periférico SPI del RP2040. */
#define SPI_FIFO_DEPTH  8u

/**
 * @struct spi_drv_bus_t
 * @brief Descriptor interno de estado para un controlador SPI físico (@c spi0 o @c spi1).
 */
typedef struct {
    spi_hw_t *hw;          /**< Puntero a registros de hardware PL022 (NULL si no inicializado). */
    volatile bool busy;    /**< Indica si hay una transferencia activa (modificada en ISR). */
    uint cs_pin;           /**< Pin GPIO de Chip Select activo durante la trama, o @ref SPI_DRV_CS_NONE. */

    const uint8_t *tx_buf; /**< Puntero al búfer externo persistente de transmisión (o NULL). */
    uint8_t *rx_buf;       /**< Puntero al búfer externo persistente de recepción (o NULL). */
    size_t len;            /**< Longitud total de la transferencia en bytes. */
    size_t tx_sent;        /**< Cantidad de bytes ya cargados en la FIFO de transmisión. */
    size_t rx_rcvd;        /**< Cantidad de bytes ya extraídos de la FIFO de recepción. */

    spi_drv_cb_t cb;       /**< Callback a invocar desde la ISR al concluir la transferencia. */
    spi_drv_stats_t stats; /**< Métricas acumuladas de errores, rechazos y tiempo máximo ISR. */
} spi_drv_bus_t;

/** @brief Arreglo estático con el estado de los dos controladores SPI del RP2040 (@c spi0 y @c spi1). */
static spi_drv_bus_t g_spi_bus[2] = {0};

/**
 * @brief Valida la instancia SPI y devuelve su descriptor interno si está inicializado.
 *
 * @param[in] spi Instancia de hardware del Pico SDK (@c spi0 o @c spi1).
 * @return Puntero a @ref spi_drv_bus_t si es válido y activo; NULL en caso contrario.
 */
static inline spi_drv_bus_t *get_bus(spi_inst_t *spi) {
    if ((spi != spi0) && (spi != spi1)) {
        return NULL;
    }
    spi_drv_bus_t *b = &g_spi_bus[spi_get_index(spi)];
    return (b->hw != NULL) ? b : NULL;
}

/**
 * @brief Vacía y descarta cualquier byte residual presente en la FIFO de recepción.
 *
 * @param[in,out] hw Puntero a los registros de hardware del controlador SPI.
 */
static inline void flush_rx_fifo(spi_hw_t *hw) {
    while (hw->sr & SPI_SSPSR_RNE_BITS) {
        (void)hw->dr;
    }
}

/**
 * @brief Alimenta la FIFO de transmisión manteniendo como máximo @ref SPI_FIFO_DEPTH bytes en vuelo.
 *
 * @details Restringir @c (tx_sent - rx_rcvd) < SPI_FIFO_DEPTH evita por construcción cualquier
 * desbordamiento (overrun) en la FIFO de recepción incluso si la atención de la ISR se retrasa.
 *
 * @param[in,out] b Puntero al descriptor interno del bus SPI.
 */
static void pump_tx_fifo(spi_drv_bus_t *b) {
    spi_hw_t *hw = b->hw;

    /* Mantener como máximo 8 bytes en vuelo garantiza que la RX FIFO nunca haga overrun */
    while ((hw->sr & SPI_SSPSR_TNF_BITS) &&
           (b->tx_sent < b->len) &&
           ((b->tx_sent - b->rx_rcvd) < SPI_FIFO_DEPTH)) {
        uint8_t out = (b->tx_buf != NULL) ? b->tx_buf[b->tx_sent] : 0xFFu;
        hw->dr = out;
        b->tx_sent++;
    }
}

/**
 * @brief Finaliza la transacción actual, deshabilita interrupciones, libera CS e invoca el callback.
 *
 * @param[in,out] b  Puntero al descriptor interno del bus SPI.
 * @param[in]     st Código de estado final (@c SPI_DRV_OK o @c SPI_DRV_ERROR).
 */
static void finish_txn(spi_drv_bus_t *b, spi_drv_status_t st) {
    b->hw->imsc = 0u;
    b->hw->icr  = SPI_SSPICR_RORIC_BITS | SPI_SSPICR_RTIC_BITS;

    if (b->cs_pin != SPI_DRV_CS_NONE) {
        gpio_put(b->cs_pin, 1); /* Subir CS solo cuando ya llegó el último byte RX */
    }

    spi_drv_cb_t cb = b->cb;
    b->busy = false; /* Liberar antes del callback para permitir encadenar otra trama */

    if (cb != NULL) {
        cb(st);
    }
}

/**
 * @brief Rutina común de servicio de interrupción para @c spi0 y @c spi1.
 *
 * @details Gestiona errores de RX Overrun (@c RORMIS), drena los bytes recibidos en la RX FIFO,
 * limpia el timeout de recepción (@c RTMIS), recarga la TX FIFO y mide la latencia máxima de ISR.
 *
 * @param[in,out] b Puntero al descriptor interno del bus que disparó la interrupción.
 */
static void spi_isr_common(spi_drv_bus_t *b) {
    uint32_t t0  = time_us_32();
    spi_hw_t *hw = b->hw;
    uint32_t mis = hw->mis;

    if (!b->busy) {
        hw->imsc = 0u;
        hw->icr  = SPI_SSPICR_RORIC_BITS | SPI_SSPICR_RTIC_BITS;
    } else if (mis & SPI_SSPMIS_RORMIS_BITS) {
        /* Error de desbordamiento en RX FIFO */
        flush_rx_fifo(hw);
        b->stats.error_count++;
        finish_txn(b, SPI_DRV_ERROR);
    } else {
        /* 1. Vaciar todo lo disponible en RX FIFO */
        while ((hw->sr & SPI_SSPSR_RNE_BITS) && (b->rx_rcvd < b->len)) {
            uint8_t in = (uint8_t)hw->dr;
            if (b->rx_buf != NULL) {
                b->rx_buf[b->rx_rcvd] = in;
            }
            b->rx_rcvd++;
        }

        if (mis & SPI_SSPMIS_RTMIS_BITS) {
            hw->icr = SPI_SSPICR_RTIC_BITS;
        }

        /* 2. Verificar fin de trama o recargar TX FIFO */
        if (b->rx_rcvd >= b->len) {
            finish_txn(b, SPI_DRV_OK);
        } else {
            pump_tx_fifo(b);
            if (b->tx_sent >= b->len) {
                /* Ya se cargaron todos los TX: apagar TXIM y esperar los últimos RX */
                hw->imsc = SPI_SSPIMSC_RXIM_BITS |
                           SPI_SSPIMSC_RTIM_BITS |
                           SPI_SSPIMSC_RORIM_BITS;
            }
        }
    }

    uint32_t dt = time_us_32() - t0;
    if (dt > b->stats.max_isr_us) {
        b->stats.max_isr_us = dt;
    }
}

/** @brief Vector de interrupción exclusivo asignado a @c SPI0_IRQ. */
static void spi0_irq_handler(void) { spi_isr_common(&g_spi_bus[0]); }

/** @brief Vector de interrupción exclusivo asignado a @c SPI1_IRQ. */
static void spi1_irq_handler(void) { spi_isr_common(&g_spi_bus[1]); }

bool spi_drv_init(spi_inst_t *spi, uint sck_pin, uint mosi_pin, uint miso_pin, uint32_t baud_hz) {
    if (((spi != spi0) && (spi != spi1)) || (baud_hz == 0u)) {
        return false;
    }

    uint idx = spi_get_index(spi);
    spi_drv_bus_t *b = &g_spi_bus[idx];
    memset(b, 0, sizeof(*b));

    spi_init(spi, baud_hz);
    spi_set_format(spi, 8u, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);

    gpio_set_function(sck_pin, GPIO_FUNC_SPI);
    gpio_set_function(mosi_pin, GPIO_FUNC_SPI);
    gpio_set_function(miso_pin, GPIO_FUNC_SPI);

    spi_hw_t *hw = spi_get_hw(spi);
    hw->imsc = 0u;
    hw->icr  = SPI_SSPICR_RORIC_BITS | SPI_SSPICR_RTIC_BITS;
    flush_rx_fifo(hw);

    uint irq_num = (idx == 0u) ? SPI0_IRQ : SPI1_IRQ;
    irq_set_exclusive_handler(irq_num, (idx == 0u) ? spi0_irq_handler : spi1_irq_handler);
    irq_set_enabled(irq_num, true);

    b->hw = hw;
    return true;
}

void spi_drv_cs_init(uint cs_pin) {
    gpio_init(cs_pin);
    gpio_set_dir(cs_pin, GPIO_OUT);
    gpio_put(cs_pin, 1); /* Inactivo en alto */
}

bool spi_drv_is_busy(spi_inst_t *spi) {
    spi_drv_bus_t *b = get_bus(spi);
    return (b != NULL) ? b->busy : false;
}

spi_drv_status_t spi_drv_transfer(spi_inst_t *spi, uint cs_pin,
                                  const uint8_t *tx_buf, uint8_t *rx_buf,
                                  size_t len, spi_drv_cb_t cb) {
    spi_drv_bus_t *b = get_bus(spi);
    if ((b == NULL) || (len == 0u) || ((tx_buf == NULL) && (rx_buf == NULL))) {
        return SPI_DRV_INVALID;
    }

    uint32_t irq_state = save_and_disable_interrupts();
    if (b->busy) {
        b->stats.busy_drop_count++;
        restore_interrupts(irq_state);
        return SPI_DRV_BUSY;
    }

    b->busy    = true;
    b->cs_pin  = cs_pin;
    b->tx_buf  = tx_buf;
    b->rx_buf  = rx_buf;
    b->len     = len;
    b->tx_sent = 0u;
    b->rx_rcvd = 0u;
    b->cb      = cb;

    b->hw->imsc = 0u;
    b->hw->icr  = SPI_SSPICR_RORIC_BITS | SPI_SSPICR_RTIC_BITS;
    flush_rx_fifo(b->hw);

    if (cs_pin != SPI_DRV_CS_NONE) {
        gpio_put(cs_pin, 0);
    }

    pump_tx_fifo(b); /* Cargar hasta los primeros 8 bytes */

    uint32_t mask = SPI_SSPIMSC_RXIM_BITS |
                    SPI_SSPIMSC_RTIM_BITS |
                    SPI_SSPIMSC_RORIM_BITS;
    if (b->tx_sent < b->len) {
        mask |= SPI_SSPIMSC_TXIM_BITS;
    }
    b->hw->imsc = mask;

    restore_interrupts(irq_state);
    return SPI_DRV_OK;
}

void spi_drv_get_stats(spi_inst_t *spi, spi_drv_stats_t *out) {
    spi_drv_bus_t *b = get_bus(spi);
    if ((b == NULL) || (out == NULL)) {
        return;
    }
    uint32_t irq_state = save_and_disable_interrupts();
    *out = b->stats;
    restore_interrupts(irq_state);
}