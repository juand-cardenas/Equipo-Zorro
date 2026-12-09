#ifndef LOGGER_SD_H
#define LOGGER_SD_H

#include <stdbool.h>
#include <stdint.h>
#include "DS3231_Reloj.h"

typedef struct {
    DS3231_Reloj_fecha_t fecha;
    bool hora_ok;
    float indice_uv;
    float lluvia_pct;
    float viento_ms;
    float rafaga_ms;
    uint8_t beaufort;
    bool veleta_ok;
    float direccion_deg;
    const char *direccion_cardinal;
    bool bme_ok;
    float temp_c;
    float hum_pct;
    float pres_hpa;
} registro_meteo_t;

bool logger_sd_init(void);
bool logger_sd_guardar(const registro_meteo_t *r);

#endif /* LOGGER_SD_H */