#ifndef BME280_H
#define BME280_H

#include <stdbool.h>
#include <stdint.h>
#include "hardware/i2c.h"

/* Dirección I2C del BME280: 0x76 (SDO a GND) o 0x77 (SDO a VCC) */
#define BME280_ADDR_PRIMARY   0x76
#define BME280_ADDR_SECONDARY 0x77

typedef struct {
    float temperature_c; /* Temperatura en °C */
    float pressure_hpa;  /* Presión en hPa (milibares) */
    float humidity_pct;  /* Humedad relativa en % */
} bme280_data_t;

/**
 * @brief Inicializa el BME280, lee sus coeficientes de calibración y lo configura.
 * @note Esta función espera internamente a que terminen las transferencias del driver.
 */
bool bme280_init(i2c_inst_t *i2c, uint8_t addr);

/**
 * @brief Lee los registros ADC del BME280 y calcula temperatura, presión y humedad.
 */
bool bme280_read(i2c_inst_t *i2c, uint8_t addr, bme280_data_t *out);

#endif