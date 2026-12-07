#ifndef modulo_MH_RD
#define modulo_MH_RD

#include <stdint.h>

// Pin y canal ADC del sensor
#define LLUVIA_GPIO     27    // GP27 = ADC1
#define LLUVIA_CANAL        1     // canal = GPIO - 26

// Inicializa el pin del sensor
void lluvia_init(void);

// Devuelve el voltaje promedio en voltios
float lluvia_leer_voltaje(uint16_t muestras);

// Devuelve la humedad/lluvia como porcentaje (0 = seco, 100 = mojado)
float lluvia_leer_porcentaje(uint16_t muestras);

#endif