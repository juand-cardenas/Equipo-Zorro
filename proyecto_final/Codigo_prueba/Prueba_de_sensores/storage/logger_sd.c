#include "logger_sd.h"
#include "ff.h"
#include <stdio.h>
#include <string.h>

#define ARCHIVO_CSV "datos.csv"
#define ENCABEZADO  "fecha,uv,lluvia_pct,viento_ms,rafaga_ms,beaufort," \
                    "dir_deg,dir_cardinal,temp_c,hum_pct,pres_hpa\r\n"

static FATFS g_fs;
static bool g_sd_montada = false;

bool logger_sd_init(void) {
    FRESULT fr = f_mount(&g_fs, "", 1);   /* 1 = montar de inmediato */
    if (fr != FR_OK) {
        g_sd_montada = false;
        return false;
    }
    g_sd_montada = true;

    FIL fp;
    fr = f_open(&fp, ARCHIVO_CSV, FA_OPEN_APPEND | FA_WRITE);
    if (fr != FR_OK) {
        return false;
    }

    /* Si el archivo está vacío (recién creado), escribir encabezado */
    if (f_size(&fp) == 0) {
        UINT bw = 0;
        const UINT n = (UINT)strlen(ENCABEZADO);
        fr = f_write(&fp, ENCABEZADO, n, &bw);
        if (fr != FR_OK || bw != n) {
            f_close(&fp);
            return false;
        }
    }
    return (f_close(&fp) == FR_OK);
}

bool logger_sd_guardar(const registro_meteo_t *r) {
    if (!g_sd_montada || (r == NULL)) {
        return false;
    }

    char fecha_str[24];
    if (r->hora_ok) {
        snprintf(fecha_str, sizeof(fecha_str), "%04u-%02u-%02u %02u:%02u:%02u",
                 (unsigned)r->fecha.anio, (unsigned)r->fecha.mes, (unsigned)r->fecha.dia,
                 (unsigned)r->fecha.hora, (unsigned)r->fecha.min, (unsigned)r->fecha.seg);
    } else {
        snprintf(fecha_str, sizeof(fecha_str), "SIN_HORA");
    }

    char veleta_str[32];
    if (r->veleta_ok) {
        snprintf(veleta_str, sizeof(veleta_str), "%.1f,%s",
                 r->direccion_deg, r->direccion_cardinal ? r->direccion_cardinal : "");
    } else {
        snprintf(veleta_str, sizeof(veleta_str), ",");
    }

    char bme_str[40];
    if (r->bme_ok) {
        snprintf(bme_str, sizeof(bme_str), "%.2f,%.1f,%.1f",
                 r->temp_c, r->hum_pct, r->pres_hpa);
    } else {
        snprintf(bme_str, sizeof(bme_str), ",,");
    }

    char linea[180];
    int len = snprintf(linea, sizeof(linea),
                       "%s,%.2f,%.0f,%.1f,%.1f,%u,%s,%s\r\n",
                       fecha_str, r->indice_uv, r->lluvia_pct,
                       r->viento_ms, r->rafaga_ms, (unsigned)r->beaufort,
                       veleta_str, bme_str);
    if (len <= 0 || len >= (int)sizeof(linea)) {
        return false;
    }

    FIL fp;
    FRESULT fr = f_open(&fp, ARCHIVO_CSV, FA_OPEN_APPEND | FA_WRITE);
    if (fr != FR_OK) {
        return false;
    }

    UINT bw = 0;
    fr = f_write(&fp, linea, (UINT)len, &bw);
    FRESULT fr_close = f_close(&fp);   /* vacía caché y actualiza la FAT */

    return (fr == FR_OK) && (fr_close == FR_OK) && (bw == (UINT)len);
}

/* FatFs invoca esta función automáticamente al crear o modificar archivos */
DWORD get_fattime(void) {
    DS3231_Reloj_fecha_t f;
    if (!DS3231_Reloj_leer_fecha(&f) || (f.anio < 1980u)) {
        /* Fecha de respaldo si el RTC falla: 2025-01-01 00:00:00 */
        return ((DWORD)(2025u - 1980u) << 25) | ((DWORD)1u << 21) | ((DWORD)1u << 16);
    }

    return ((DWORD)(f.anio - 1980u) << 25)
         | ((DWORD)f.mes << 21)
         | ((DWORD)f.dia << 16)
         | ((DWORD)f.hora << 11)
         | ((DWORD)f.min << 5)
         | ((DWORD)(f.seg >> 1));
}