#ifndef SPI_DRIVER_H
#define SPI_DRIVER_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "hardware/spi.h"

/** @brief Usar como cs_pin si deseas controlar el Chip Select manualmente fuera del driver. */
#define SPI_DRV_CS_NONE  0xFFu

typedef enum {
    SPI_DRV_OK = 0,
    SPI_DRV_BUSY,
    SPI_DRV_INVALID,
    SPI_DRV_ERROR
} spi_drv_status_t;

typedef void (*spi_drv_cb_t)(spi_drv_status_t status);

typedef struct {
    uint32_t error_count;     /**< Errores de RX Overrun (ROR). */
    uint32_t busy_drop_count; /**< Transferencias rechazadas por bus ocupado. */
    uint32_t max_isr_us;      /**< Peor duración registrada de la ISR [us]. */
} spi_drv_stats_t;

bool spi_drv_init(spi_inst_t *spi, uint sck_pin, uint mosi_pin, uint miso_pin, uint32_t baud_hz);
void spi_drv_cs_init(uint cs_pin);
bool spi_drv_is_busy(spi_inst_t *spi);

spi_drv_status_t spi_drv_transfer(spi_inst_t *spi, uint cs_pin,
                                  const uint8_t *tx_buf, uint8_t *rx_buf,
                                  size_t len, spi_drv_cb_t cb);

void spi_drv_get_stats(spi_inst_t *spi, spi_drv_stats_t *out);

#endif /* SPI_DRIVER_H */
