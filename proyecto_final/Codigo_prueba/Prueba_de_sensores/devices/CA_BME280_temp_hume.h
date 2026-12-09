#ifndef CA_BME280_temp_hume_H
#define CA_BME280_temp_hume_H

#include <stdint.h>
#include <stdbool.h>

// Pines I2C (I2C0)
#define BME280_SDA_GPIO   4
#define BME280_SCL_GPIO   5

// Dirección I2C: 0x76 (SDO a GND) o 0x77 (SDO a VCC)
#define BME280_ADDR       0x76

// Inicializa I2C, verifica el chip y lo configura.
// Devuelve true si todo salió bien.
bool bme280_init(void);

// Lee temperatura (°C), humedad (%HR) y presión (hPa).
// Devuelve false si falla la comunicación.
bool bme280_leer(float *temperatura, float *humedad, float *presion);

#endif