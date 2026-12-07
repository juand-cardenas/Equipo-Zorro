#ifndef GUVA_S12SD_H
#define GUVA_S12SD_H

#include <stdint.h>

// Pin y canal ADC del sensor
#define GUVA_GPIO     26    // GP26 = ADC0
#define GUVA_CANAL    0     // canal = GPIO - 26

// Inicializa el pin del sensor
void guva_init(void);

// Devuelve el voltaje promedio en voltios
float guva_leer_voltaje(uint16_t muestras);

// Devuelve el índice UV aproximado
float guva_leer_indice_uv(uint16_t muestras);

#endif