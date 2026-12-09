/**
 * @file logger_sd.c
 * @brief Implementación del registrador de datos en formato CSV sobre FatFs y soporte de reloj FAT.
 *
 * @details Gestiona el montaje de la partición FAT en la microSD, el formateo de registros
 * meteorológicos hacia @c datos.csv y provee el hook @c get_fattime() requerido por la librería
 * FatFs para estampar fechas reales desde el RTC DS3231 en los metadatos de los archivos.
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

#include "logger_sd.h"
#include "ff.h"
#include <stdio.h>
#include <string.h>

/** @brief Nombre del archivo CSV donde se almacenan los registros meteorológicos. */
#define ARCHIVO_CSV "datos.csv"

/** @brief Línea de encabezados de columna escrita al crear un archivo CSV nuevo. */
#define ENCABEZADO  "fecha,uv,lluvia_pct,viento_ms,rafaga_ms,beaufort," \
                    "dir_deg,dir_cardinal,temp_c,hum_pct,pres_hpa\r\n"

/** @brief Instancia global del objeto de sistema de archivos FatFs. */
static FATFS g_fs;

/** @brief Bandera que indica si la unidad microSD se encuentra montada correctamente. */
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

/**
 * @brief Proporciona la fecha y hora actual empaquetada en formato DOS/FAT para FatFs.
 *
 * @details Función de enlace (hook) invocada automáticamente por FatFs cada vez que se crea
 * o modifica un archivo en la tarjeta microSD. Consulta el RTC DS3231 y, en caso de fallo o
 * año inválido, retorna una marca de tiempo de respaldo correspondiente al 1 de enero de 2025.
 *
 * @return Marca de tiempo de 32 bits en formato estándar FAT (bits 31:25 año desde 1980,
 * bits 24:21 mes, bits 20:16 día, bits 15:11 hora, bits 10:5 minutos, bits 4:0 segundos/2).
 */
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