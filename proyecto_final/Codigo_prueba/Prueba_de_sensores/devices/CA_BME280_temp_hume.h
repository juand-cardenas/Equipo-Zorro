/**
 * @file CA_BME280_temp_hume.h
 * @brief Interfaz del controlador I2C para el sensor ambiental Bosch BME280 (temperatura, humedad y presión).
 *
 * @details Define la asignación de pines I2C, la dirección esclava del sensor y las funciones
 * públicas para inicializar el dispositivo, cargar sus parámetros de calibración de fábrica y
 * leer las variables meteorológicas compensadas.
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

#ifndef CA_BME280_temp_hume_H
#define CA_BME280_temp_hume_H

#include <stdint.h>
#include <stdbool.h>

// Pines I2C (I2C0)

/** @brief Pin GPIO asignado a la línea de datos SDA del bus I2C0. */
#define BME280_SDA_GPIO   4

/** @brief Pin GPIO asignado a la línea de reloj SCL del bus I2C0. */
#define BME280_SCL_GPIO   5

// Dirección I2C: 0x76 (SDO a GND) o 0x77 (SDO a VCC)

/** @brief Dirección I2C de 7 bits del sensor BME280 (0x76 cuando SDO está conectado a GND). */
#define BME280_ADDR       0x76

/**
 * @brief Verifica la presencia del sensor BME280, carga su calibración y lo configura en modo normal.
 *
 * @details Comprueba que el registro de identificación devuelva @c 0x60, ejecuta un reinicio por
 * software, lee los coeficientes de compensación almacenados en memoria no volátil (NVM) y
 * establece sobremuestreo x1 para temperatura, presión y humedad sin filtro IIR.
 *
 * @return true Si el chip respondió correctamente y quedó configurado.
 * @return false Si falló la comunicación I2C o el identificador del chip no corresponde a un BME280.
 */
// Inicializa I2C, verifica el chip y lo configura.
// Devuelve true si todo salió bien.
bool bme280_init(void);

/**
 * @brief Lee y compensa los valores actuales de temperatura, humedad relativa y presión atmosférica.
 *
 * @details Adquiere en ráfaga los 8 bytes de datos crudos (ADC) desde el registro @c 0xF7 y aplica
 * las fórmulas de compensación de punto fijo especificadas en la hoja de datos de Bosch.
 *
 * @param[out] temperatura Puntero donde se almacenará la temperatura en grados Celsius (°C).
 * @param[out] humedad Puntero donde se almacenará la humedad relativa en porcentaje (%HR).
 * @param[out] presion Puntero donde se almacenará la presión atmosférica en hectopascales (hPa).
 * @return true Si la lectura I2C y el cálculo de compensación se realizaron con éxito.
 * @return false Si ocurrió un error de comunicación en el bus I2C.
 */
// Lee temperatura (°C), humedad (%HR) y presión (hPa).
// Devuelve false si falla la comunicación.
bool bme280_leer(float *temperatura, float *humedad, float *presion);

#endif