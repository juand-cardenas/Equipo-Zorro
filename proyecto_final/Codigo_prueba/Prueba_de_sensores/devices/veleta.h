#ifndef VELETA_H
#define VELETA_H

#include <stdint.h>
#include <stdbool.h>
#include "I2C_driver.h"

#define AS5600_ADDR            0x36u
#define AS5600_REG_STATUS      0x0Bu
#define AS5600_ANGLE_H_MASK    0x0Fu

#define AS5600_STATUS_MD       (1u << 5) /* Imán detectado */
#define AS5600_STATUS_ML       (1u << 4) /* Imán muy lejos */
#define AS5600_STATUS_MH       (1u << 3) /* Imán muy cerca */

typedef struct {
    i2c_inst_t *i2c;           /* Instancia i2c0 o i2c1 */
    uint8_t rx_buf[3];         /* Buffer persistente: [0]=STATUS, [1]=RAW_H, [2]=RAW_L */

    volatile bool pending;     /* true mientras la transacción I2C está en curso */
    volatile bool data_ready;  /* true cuando hay una muestra nueva lista para leer */
    volatile bool last_error;  /* true si la última transacción terminó en I2C_DRV_ERROR */

    volatile uint16_t raw_angle;
    volatile bool magnet_ok;

    float zero_offset_deg;     /* Compensación en grados para alinear el Norte (0°) */
} as5600_t;

void as5600_init(as5600_t *dev, i2c_inst_t *i2c, float zero_offset_deg);
i2c_drv_status_t as5600_trigger_read(as5600_t *dev);
bool as5600_get_sample(as5600_t *dev, float *degrees_out, bool *magnet_ok_out);
void as5600_abort_read(as5600_t *dev);

#endif /* VELETA_H */