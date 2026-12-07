#include "veleta.h"
#include "hardware/sync.h"
#include <stddef.h>

/* Puntero a la instancia en vuelo (necesario porque i2c_drv_cb_t no recibe contexto) */
static as5600_t *volatile s_active_dev = NULL;

/* Se ejecuta dentro de la ISR de I2C: solo operaciones enteras y rápidas */
static void as5600_i2c_cb(i2c_drv_status_t st) {
    as5600_t *dev = s_active_dev;
    s_active_dev = NULL;

    /* Si dev es NULL o ya no estaba pendiente (fue abortado por timeout), ignorar */
    if ((dev == NULL) || !dev->pending) {
        return;
    }

    if (st == I2C_DRV_OK) {
        uint8_t status = dev->rx_buf[0];
        dev->magnet_ok = ((status & AS5600_STATUS_MD) != 0u) &&
                         ((status & AS5600_STATUS_ML) == 0u) &&
                         ((status & AS5600_STATUS_MH) == 0u);

        dev->raw_angle = (((uint16_t)(dev->rx_buf[1] & AS5600_ANGLE_H_MASK)) << 8) |
                         (uint16_t)dev->rx_buf[2];

        dev->last_error = false;
        dev->data_ready = true;
    } else {
        dev->last_error = true;
    }

    dev->pending = false;
}

void as5600_init(as5600_t *dev, i2c_inst_t *i2c, float zero_offset_deg) {
    if (dev == NULL) {
        return;
    }

    dev->i2c             = i2c;
    dev->rx_buf[0]       = 0u;
    dev->rx_buf[1]       = 0u;
    dev->rx_buf[2]       = 0u;
    dev->pending         = false;
    dev->data_ready      = false;
    dev->last_error      = false;
    dev->raw_angle       = 0u;
    dev->magnet_ok       = false;
    dev->zero_offset_deg = zero_offset_deg;
}

i2c_drv_status_t as5600_trigger_read(as5600_t *dev) {
    if ((dev == NULL) || (dev->i2c == NULL)) {
        return I2C_DRV_INVALID;
    }
    if (dev->pending || (s_active_dev != NULL)) {
        return I2C_DRV_BUSY;
    }

    dev->pending = true;
    s_active_dev = dev;

    /* Lee STATUS (0x0B), RAW_ANGLE_H (0x0C) y RAW_ANGLE_L (0x0D) en una sola trama */
    i2c_drv_status_t st = i2c_drv_read_reg(dev->i2c,
                                           AS5600_ADDR,
                                           AS5600_REG_STATUS,
                                           dev->rx_buf,
                                           3u,
                                           as5600_i2c_cb);
    if (st != I2C_DRV_OK) {
        dev->pending = false;
        s_active_dev = NULL;
    }
    return st;
}

bool as5600_get_sample(as5600_t *dev, float *degrees_out, bool *magnet_ok_out) {
    if ((dev == NULL) || !dev->data_ready) {
        return false;
    }

    /* Copia atómica rápida para evitar leer datos a medias frente a la ISR */
    uint32_t irq_state = save_and_disable_interrupts();
    uint16_t raw       = dev->raw_angle;
    bool mag_ok        = dev->magnet_ok;
    dev->data_ready    = false;
    restore_interrupts(irq_state);

    /* Conversión en punto flotante fuera de la ISR */
    if (degrees_out != NULL) {
        float deg = ((float)raw * (360.0f / 4096.0f)) - dev->zero_offset_deg;
        if (deg < 0.0f) {
            deg += 360.0f;
        } else if (deg >= 360.0f) {
            deg -= 360.0f;
        }
        *degrees_out = deg;
    }

    if (magnet_ok_out != NULL) {
        *magnet_ok_out = mag_ok;
    }
    return true;
}

void as5600_abort_read(as5600_t *dev) {
    if (dev == NULL) {
        return;
    }
    uint32_t irq_state = save_and_disable_interrupts();
    dev->pending    = false;
    dev->last_error = true;
    if (s_active_dev == dev) {
        s_active_dev = NULL;
    }
    restore_interrupts(irq_state);
}