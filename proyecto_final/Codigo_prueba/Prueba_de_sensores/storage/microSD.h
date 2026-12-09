/**
 * @file microSD.h
 * @brief Interfaz del controlador de bajo nivel para tarjetas de memoria microSD mediante bus SPI.
 *
 * @details Define la asignación de pines hardware de la Raspberry Pi Pico W y las funciones públicas
 * para inicializar tarjetas SD/SDHC, consultar su capacidad en sectores y realizar operaciones de
 * lectura y escritura de bloques de 512 bytes.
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

#ifndef MICROSD_H
#define MICROSD_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "SPI_driver.h"

/** @brief Instancia del periférico SPI hardware utilizada para la tarjeta microSD. */
#define SD_PORT    spi0

/** @brief Pin GPIO asignado a la línea MISO (Master In Slave Out / DO). */
#define PIN_MISO   16

/** @brief Pin GPIO asignado a la línea CS (Chip Select) controlada por software. */
#define PIN_CS     17

/** @brief Pin GPIO asignado a la señal de reloj SCK del bus SPI. */
#define PIN_SCK    18

/** @brief Pin GPIO asignado a la línea MOSI (Master Out Slave In / DI). */
#define PIN_MOSI   19

/**
 * @brief Inicializa la interfaz SPI y ejecuta la secuencia de arranque de la tarjeta microSD.
 *
 * @details Configura el bus SPI a 400 kHz, envía los pulsos de sincronización iniciales,
 * identifica la versión de la tarjeta (SD v1.x o SDHC/SDXC v2.0 mediante CMD0/CMD8/ACMD41/CMD58)
 * y eleva la velocidad del reloj a 4 MHz para operaciones normales.
 *
 * @return true Si la tarjeta respondió correctamente y quedó lista para operar.
 * @return false Si ocurrió un error de comunicación, voltaje incompatible o tiempo de espera agotado.
 */
bool sd_init(void);

/**
 * @brief Indica si la tarjeta microSD fue inicializada exitosamente.
 *
 * @return true Si la tarjeta está lista para operaciones de lectura y escritura.
 * @return false Si la tarjeta no ha sido inicializada o falló su inicialización.
 */
bool sd_is_initialized(void);

/**
 * @brief Sincroniza y verifica que la tarjeta microSD haya finalizado operaciones internas pendientes.
 *
 * @details Selecciona brevemente la tarjeta esperando que la línea MISO quede en alto (0xFF)
 * antes de liberarla.
 *
 * @return true Si la tarjeta respondió como disponible dentro del tiempo límite.
 * @return false Si la tarjeta no está inicializada o permanece ocupada.
 */
bool sd_sync(void);

/**
 * @brief Obtiene la capacidad total de la tarjeta microSD expresada en sectores de 512 bytes.
 *
 * @details Envía el comando @c CMD9 para leer el registro CSD (Card-Specific Data) v2.0
 * y calcula el número total de bloques disponibles.
 *
 * @return Número total de sectores de 512 bytes, o 0 si ocurre un error o el formato CSD no es v2.0.
 */
uint32_t sd_get_sector_count(void);

/**
 * @brief Lee uno o múltiples bloques consecutivos de 512 bytes desde la tarjeta microSD.
 *
 * @param[out] buff Puntero al búfer de destino donde se almacenarán los datos leídos (mínimo @p count * 512 bytes).
 * @param[in] sector Dirección del sector inicial (LBA) a leer.
 * @param[in] count Cantidad de bloques de 512 bytes a leer consecutivamente.
 * @return true Si todos los bloques se leyeron sin errores.
 * @return false Si la tarjeta no está lista, los parámetros son inválidos o falló la transferencia SPI.
 */
bool sd_read_blocks(uint8_t *buff, uint32_t sector, uint32_t count);

/**
 * @brief Escribe uno o múltiples bloques consecutivos de 512 bytes hacia la tarjeta microSD.
 *
 * @param[in] buff Puntero al búfer de origen con los datos a escribir (mínimo @p count * 512 bytes).
 * @param[in] sector Dirección del sector inicial (LBA) donde se escribirán los datos.
 * @param[in] count Cantidad de bloques de 512 bytes a escribir consecutivamente.
 * @return true Si todos los bloques fueron aceptados y grabados correctamente por la tarjeta.
 * @return false Si la tarjeta no está lista, rechazó algún bloque o expiró el tiempo de espera.
 */
bool sd_write_blocks(const uint8_t *buff, uint32_t sector, uint32_t count);

#endif /* MICROSD_H */