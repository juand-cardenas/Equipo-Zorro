/**
 * @file SPI_driver.h
 * @brief Driver maestro SPI no bloqueante (polling + IRQs) para spi0 y spi1 en RP2040.
 *
 * @details Define los códigos de estado de transferencia, el tipo de callback de finalización
 * en contexto de interrupción, las métricas de diagnóstico e instrumentación por bus y la API
 * pública para inicializar controladores SPI, gestionar líneas Chip Select (CS) y ejecutar
 * transferencias full-duplex asíncronas mediante las FIFOs de hardware del RP2040.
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

#ifndef SPI_DRIVER_H
#define SPI_DRIVER_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "hardware/spi.h"

/** @brief Usar como cs_pin si deseas controlar el Chip Select manualmente fuera del driver. */
#define SPI_DRV_CS_NONE  0xFFu

/**
 * @enum spi_drv_status_t
 * @brief Códigos de estado retornados por las operaciones del driver SPI.
 */
typedef enum {
    SPI_DRV_OK = 0,  /**< Transferencia aceptada o finalizada correctamente. */
    SPI_DRV_BUSY,    /**< Bus SPI ocupado atendiendo otra transacción en curso. */
    SPI_DRV_INVALID, /**< Parámetro inválido, punteros nulos o controlador no inicializado. */
    SPI_DRV_ERROR    /**< Error de hardware durante la transferencia (RX Overrun). */
} spi_drv_status_t;

/**
 * @brief Callback invocado desde la ISR al finalizar una transferencia SPI.
 * @warning Se ejecuta en contexto de interrupción: debe ser breve y no bloqueante.
 *
 * @param[in] status Resultado final de la transacción (@c SPI_DRV_OK o @c SPI_DRV_ERROR).
 */
typedef void (*spi_drv_cb_t)(spi_drv_status_t status);

/**
 * @struct spi_drv_stats_t
 * @brief Métricas de diagnóstico e instrumentación acumuladas por bus SPI.
 */
typedef struct {
    uint32_t error_count;     /**< Errores de RX Overrun (ROR). */
    uint32_t busy_drop_count; /**< Transferencias rechazadas por bus ocupado. */
    uint32_t max_isr_us;      /**< Peor duración registrada de la ISR [us]. */
} spi_drv_stats_t;

/**
 * @brief Inicializa un bus SPI físico (@c spi0 o @c spi1), sus pines GPIO y su interrupción.
 *
 * @details Configura el periférico PL022 en modo maestro de 8 bits (SPI Modo 0: CPOL=0, CPHA=0,
 * MSB primero), asigna las funciones alternas GPIO para SCK, MOSI y MISO, limpia las FIFOs y
 * registra el manejador exclusivo de interrupción (@c SPI0_IRQ o @c SPI1_IRQ).
 *
 * @param[in] spi      Instancia de hardware (@c spi0 o @c spi1).
 * @param[in] sck_pin  Número de GPIO para la señal de reloj SCK.
 * @param[in] mosi_pin Número de GPIO para la línea MOSI (Master Out Slave In).
 * @param[in] miso_pin Número de GPIO para la línea MISO (Master In Slave Out).
 * @param[in] baud_hz  Frecuencia de reloj SPI deseada en Hz.
 * @return true Si el controlador SPI se inicializó correctamente.
 * @return false Si @p spi no es una instancia válida o @p baud_hz es 0.
 */
bool spi_drv_init(spi_inst_t *spi, uint sck_pin, uint mosi_pin, uint miso_pin, uint32_t baud_hz);

/**
 * @brief Inicializa un pin GPIO como salida digital para control de Chip Select (CS) activo en bajo.
 *
 * @param[in] cs_pin Número de GPIO asignado a la línea Chip Select del dispositivo esclavo.
 */
void spi_drv_cs_init(uint cs_pin);

/**
 * @brief Consulta si el controlador SPI especificado tiene una transferencia en curso.
 *
 * @param[in] spi Instancia de hardware (@c spi0 o @c spi1).
 * @return true Si el bus está ocupado; false Si está libre o no ha sido inicializado.
 */
bool spi_drv_is_busy(spi_inst_t *spi);

/**
 * @brief Inicia de forma no bloqueante una transferencia SPI full-duplex de longitud arbitraria.
 *
 * @details Si @p cs_pin es distinto de @ref SPI_DRV_CS_NONE, el driver baja la línea CS antes de
 * iniciar el envío y la vuelve a subir automáticamente al recibir el último byte. Si @p tx_buf es
 * NULL, transmite bytes dummy (@c 0xFF); si @p rx_buf es NULL, descarta los bytes recibidos.
 *
 * @note Los búferes @p tx_buf y @p rx_buf (cuando no son NULL) deben permanecer válidos en memoria
 * hasta que se ejecute el callback @p cb.
 *
 * @param[in]  spi    Instancia de hardware (@c spi0 o @c spi1).
 * @param[in]  cs_pin Pin GPIO del Chip Select, o @ref SPI_DRV_CS_NONE para control externo.
 * @param[in]  tx_buf Puntero al búfer persistente de transmisión (puede ser NULL para solo lectura).
 * @param[out] rx_buf Puntero al búfer persistente de recepción (puede ser NULL para solo escritura).
 * @param[in]  len    Cantidad total de bytes a transferir (> 0).
 * @param[in]  cb     Callback opcional invocado desde la ISR al concluir (puede ser NULL).
 * @return @c SPI_DRV_OK si arrancó; @c SPI_DRV_BUSY si estaba ocupado; @c SPI_DRV_INVALID si hay argumentos inválidos.
 */
spi_drv_status_t spi_drv_transfer(spi_inst_t *spi, uint cs_pin,
                                  const uint8_t *tx_buf, uint8_t *rx_buf,
                                  size_t len, spi_drv_cb_t cb);

/**
 * @brief Obtiene una copia atómica de las estadísticas de diagnóstico del bus SPI.
 *
 * @param[in]  spi Instancia de hardware (@c spi0 o @c spi1).
 * @param[out] out Puntero a la estructura @ref spi_drv_stats_t donde se copiarán las métricas.
 */
void spi_drv_get_stats(spi_inst_t *spi, spi_drv_stats_t *out);

#endif /* SPI_DRIVER_H */