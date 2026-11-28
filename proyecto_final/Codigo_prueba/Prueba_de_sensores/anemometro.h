#ifndef ANEMOMETRO_H
#define ANEMOMETRO_H

#include <stdint.h>

// Pin y canal ADC del anemómetro
#define ANEMO_GPIO        28      // GP28 = ADC2
#define ANEMO_CANAL       2       // canal = GPIO - 26

// Divisor entre el cable azul y el pin: R1 arriba (hacia el azul), R2 abajo (a GND)
// AJUSTA con los valores reales que usaste
#define ANEMO_R1_OHM      5600.0f
#define ANEMO_R2_OHM      10000.0f

// Modelo 0~60 m/s: velocidad = 12 * V   (modelo 0~30 m/s: 6 * V)
#define ANEMO_M_POR_VOLT  12.0f

// Por debajo de la velocidad de arranque se reporta 0
#define ANEMO_ARRANQUE_MS 0.3f

void    anemometro_init(void);

// Voltaje real de la salida del sensor (0 a 5 V), con el divisor ya compensado
float   anemometro_leer_voltaje(uint16_t muestras);

// Velocidad media (m/s) promediada durante ventana_ms.
// Si rafaga no es NULL, devuelve ahí la velocidad máxima de la ventana.
float   anemometro_leer_velocidad(uint16_t ventana_ms, float *rafaga);

// Nivel Beaufort (0 a 12) para una velocidad en m/s
uint8_t anemometro_beaufort(float velocidad_ms);

#endif