#ifndef DS3231_H
#define DS3231_H

#include <stdbool.h>
#include <stdint.h>

#define DS3231_ADDR      0x68
#define DS3231_INT_GPIO  6        // pin SQW/INT del módulo

typedef struct {
    uint16_t anio;   // 2000..2099
    uint8_t  mes;    // 1..12
    uint8_t  dia;    // 1..31
    uint8_t  hora;   // 0..23
    uint8_t  min;    // 0..59
    uint8_t  seg;    // 0..59
} ds3231_fecha_t;

// Activa el oscilador y deja la línea INT en modo alarma 1. false si no responde.
bool ds3231_init(void);

// true si el reloj perdió la hora (pila agotada o primer uso).
bool ds3231_hora_perdida(void);

bool ds3231_set_fecha(const ds3231_fecha_t *f);
bool ds3231_leer_fecha(ds3231_fecha_t *f);

// Programa la alarma para base + segundos (1..86399) y libera la línea INT.
bool ds3231_programar_alarma(const ds3231_fecha_t *base, uint32_t segundos);

#endif