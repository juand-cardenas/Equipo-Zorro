/**
 * @file veleta.h
 * @brief Interfaz del controlador asíncrono I2C para el sensor magnético angular AS5600 (veleta).
 *
 * @details Define las direcciones de registro y máscaras de estado del codificador magnético
 * rotatorio de 12 bits ams AS5600, la estructura de contexto del dispositivo (@ref as5600_t) y
 * las funciones públicas para disparar lecturas no bloqueantes por interrupción I2C, obtener
 * la dirección del viento en grados azimutales y validar la intensidad del campo magnético.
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

#ifndef VELETA_H
#define VELETA_H

#include <stdint.h>
#include <stdbool.h>
#include "I2C_driver.h"

/** @brief Dirección I2C de 7 bits fija del sensor magnético angular AS5600. */
#define AS5600_ADDR            0x36u

/** @brief Dirección del registro STATUS (0x0B) del AS5600, seguido por RAW_ANGLE_H (0x0C) y RAW_ANGLE_L (0x0D). */
#define AS5600_REG_STATUS      0x0Bu

/** @brief Máscara de los 4 bits menos significativos del byte alto del ángulo crudo de 12 bits. */
#define AS5600_ANGLE_H_MASK    0x0Fu

/** @brief Bit 5 de STATUS: indica que el imán diametral fue detectado correctamente (Magnet Detected). */
#define AS5600_STATUS_MD       (1u << 5) /* Imán detectado */

/** @brief Bit 4 de STATUS: indica que el campo magnético es demasiado débil o el imán está muy lejos (Magnet Low). */
#define AS5600_STATUS_ML       (1u << 4) /* Imán muy lejos */

/** @brief Bit 3 de STATUS: indica que el campo magnético es excesivo o el imán está muy cerca (Magnet High). */
#define AS5600_STATUS_MH       (1u << 3) /* Imán muy cerca */

/**
 * @struct as5600_t
 * @brief Estructura de estado y contexto operativo para una instancia del sensor AS5600.
 */
typedef struct {
    i2c_inst_t *i2c;           /**< Puntero a la instancia hardware I2C (@c i2c0 o @c i2c1). */
    uint8_t rx_buf[3];         /**< Búfer persistente de recepción: [0]=STATUS, [1]=RAW_ANGLE_H, [2]=RAW_ANGLE_L. */

    volatile bool pending;     /**< Indica si hay una transacción I2C asíncrona actualmente en curso. */
    volatile bool data_ready;  /**< Bandera activada por la ISR cuando existe una nueva muestra lista para leer. */
    volatile bool last_error;  /**< Indica si la última transacción finalizó con error (@c I2C_DRV_ERROR). */

    volatile uint16_t raw_angle; /**< Valor crudo de 12 bits del ángulo magnético (0 a 4095). */
    volatile bool magnet_ok;     /**< Estado de validez del imán (@c MD=1, @c ML=0 y @c MH=0). */

    float zero_offset_deg;     /**< Desfase angular de calibración en grados para alinear el Norte geográfico (0°). */
} as5600_t;

/**
 * @brief Inicializa la estructura de contexto del sensor angular AS5600.
 *
 * @param[out] dev Puntero a la estructura @ref as5600_t a inicializar.
 * @param[in] i2c Instancia del periférico I2C (@c i2c0 o @c i2c1) conectada al sensor.
 * @param[in] zero_offset_deg Compensación angular en grados (0.0 a 360.0) correspondiente al punto cero (Norte).
 */
void as5600_init(as5600_t *dev, i2c_inst_t *i2c, float zero_offset_deg);

/**
 * @brief Inicia una lectura asíncrona en ráfaga (3 bytes) de estado y ángulo del AS5600.
 *
 * @details Solicita al controlador I2C basado en interrupciones la lectura consecutiva de los
 * registros @c STATUS (0x0B), @c RAW_ANGLE_H (0x0C) y @c RAW_ANGLE_L (0x0D). Al completarse,
 * el callback interno actualiza @c raw_angle, @c magnet_ok y activa @c data_ready.
 *
 * @param[in,out] dev Puntero a la instancia inicializada de @ref as5600_t.
 * @return Estado de inicio de la transacción (@c I2C_DRV_OK, @c I2C_DRV_BUSY o @c I2C_DRV_INVALID).
 */
i2c_drv_status_t as5600_trigger_read(as5600_t *dev);

/**
 * @brief Recupera de forma atómica la última muestra angular adquirida y la convierte a grados.
 *
 * @details Deshabilita brevemente las interrupciones para copiar @c raw_angle y @c magnet_ok sin
 * condiciones de carrera con la ISR I2C, limpia @c data_ready y escala el valor de 12 bits
 * al rango normalizado [0.0°, 360.0°) descontando @c zero_offset_deg.
 *
 * @param[in,out] dev Puntero a la instancia de @ref as5600_t.
 * @param[out] degrees_out Puntero opcional donde se almacena la dirección en grados (puede ser NULL).
 * @param[out] magnet_ok_out Puntero opcional donde se almacena si el imán está en rango óptimo (puede ser NULL).
 * @return true Si había una muestra nueva disponible (@c data_ready era true) y se extrajo con éxito.
 * @return false Si @p dev es NULL o aún no hay datos nuevos listos.
 */
bool as5600_get_sample(as5600_t *dev, float *degrees_out, bool *magnet_ok_out);

/**
 * @brief Aborta de forma segura una lectura asíncrona pendiente (por ejemplo, ante timeout).
 *
 * @details Restablece de manera atómica las banderas @c pending y @c s_active_dev para desbloquear
 * futuras transacciones en caso de que la interrupción I2C no llegue a completarse.
 *
 * @param[in,out] dev Puntero a la instancia de @ref as5600_t cuya lectura se desea cancelar.
 */
void as5600_abort_read(as5600_t *dev);

#endif /* VELETA_H */