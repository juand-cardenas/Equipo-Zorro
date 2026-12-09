/**
 * @file i2c_sync.h
 * @brief Envoltorio síncrono con timeout sobre el controlador maestro I2C no bloqueante (@ref I2C_driver.h).
 *
 * @details Proporciona una interfaz bloqueante y segura (acotada por tiempo máximo de espera)
 * para realizar escrituras cortas y lecturas de registros arbitrariamente largas segmentadas en
 * bloques compatibles con la FIFO de hardware, destinada a sensores compartidos como el BME280
 * y el RTC DS3231.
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

#ifndef I2C_SYNC_H
#define I2C_SYNC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "hardware/i2c.h"

/**
 * @brief Escribe de forma síncrona hasta 16 bytes hacia un dispositivo esclavo I2C.
 *
 * @details Copia los datos a un búfer persistente interno, dispara la transferencia mediante
 * @ref i2c_drv_write y espera hasta su finalización o hasta que venza el tiempo límite configurado.
 *
 * @param[in] i2c Instancia del periférico I2C (@c i2c0 o @c i2c1).
 * @param[in] addr Dirección esclava de 7 bits del dispositivo destino.
 * @param[in] datos Puntero al arreglo de bytes a transmitir (el primer byte suele indicar el registro).
 * @param[in] len Cantidad de bytes a escribir (rango válido: 1 a 16).
 * @return true Si la escritura finalizó con estado @c I2C_DRV_OK dentro del tiempo límite.
 * @return false Si @p len es inválido, el bus rechazó la orden, ocurrió error NACK o venció el timeout.
 */
// Escribe len bytes (el primero suele ser el registro). Máx. 16 bytes.
bool i2c_sync_write(i2c_inst_t *i2c, uint8_t addr, const uint8_t *datos, size_t len);

/**
 * @brief Lee de forma síncrona @p n bytes consecutivos a partir de un registro interno del esclavo.
 *
 * @details Divide automáticamente las lecturas superiores a 15 bytes en múltiples transacciones
 * sucesivas con Repeated START mediante @ref i2c_drv_read_reg, avanzando la dirección de registro
 * y el puntero de destino en cada fragmento.
 *
 * @param[in] i2c Instancia del periférico I2C (@c i2c0 o @c i2c1).
 * @param[in] addr Dirección esclava de 7 bits del dispositivo destino.
 * @param[in] reg Dirección del registro inicial a leer.
 * @param[out] dest Puntero al búfer donde se almacenarán los @p n bytes leídos.
 * @param[in] n Cantidad total de bytes a leer.
 * @return true Si todos los bloques se leyeron correctamente sin errores ni timeouts.
 * @return false Si alguna subtransferencia falló o superó el tiempo máximo de espera.
 */
// Lee n bytes desde reg (los parte en trozos de 15, el límite del driver).
bool i2c_sync_read_reg(i2c_inst_t *i2c, uint8_t addr, uint8_t reg, uint8_t *dest, size_t n);

#endif