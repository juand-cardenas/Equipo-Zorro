#ifndef I2C_SYNC_H
#define I2C_SYNC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "hardware/i2c.h"

// Escribe len bytes (el primero suele ser el registro). Máx. 16 bytes.
bool i2c_sync_write(i2c_inst_t *i2c, uint8_t addr, const uint8_t *datos, size_t len);

// Lee n bytes desde reg (los parte en trozos de 15, el límite del driver).
bool i2c_sync_read_reg(i2c_inst_t *i2c, uint8_t addr, uint8_t reg, uint8_t *dest, size_t n);

#endif