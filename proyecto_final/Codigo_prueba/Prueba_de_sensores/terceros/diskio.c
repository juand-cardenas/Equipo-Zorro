/**
 * @file diskio.c
 * @brief Implementación de la capa de abstracción de disco (Disk I/O) para FatFs sobre microSD.
 *
 * @details Conecta las llamadas estándar de la librería FatFs (@c disk_status, @c disk_initialize,
 * @c disk_read, @c disk_write y @c disk_ioctl) con el controlador de bajo nivel de la tarjeta
 * microSD implementado en @ref microSD.h para la unidad lógica 0.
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

#include "ff.h"
#include "diskio.h"
#include "microSD.h"

DSTATUS disk_status(BYTE pdrv) {
    if (pdrv != 0) return STA_NOINIT;
    return sd_is_initialized() ? 0 : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv) {
    if (pdrv != 0) return STA_NOINIT;
    if (sd_is_initialized()) return 0;
    return sd_init() ? 0 : STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count) {
    if (pdrv != 0 || count == 0) return RES_PARERR;
    if (!sd_is_initialized()) return RES_NOTRDY;
    return sd_read_blocks(buff, (uint32_t)sector, count) ? RES_OK : RES_ERROR;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count) {
    if (pdrv != 0 || count == 0) return RES_PARERR;
    if (!sd_is_initialized()) return RES_NOTRDY;
    return sd_write_blocks(buff, (uint32_t)sector, count) ? RES_OK : RES_ERROR;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff) {
    if (pdrv != 0) return RES_PARERR;
    if (!sd_is_initialized()) return RES_NOTRDY;

    switch (cmd) {
    case CTRL_SYNC:
        return sd_sync() ? RES_OK : RES_ERROR;
    case GET_SECTOR_COUNT: {
        uint32_t n = sd_get_sector_count();
        if (n == 0) return RES_ERROR;
        *(LBA_t *)buff = n;
        return RES_OK;
    }
    case GET_SECTOR_SIZE:
        *(WORD *)buff = 512;
        return RES_OK;
    case GET_BLOCK_SIZE:
        *(DWORD *)buff = 1;
        return RES_OK;
    default:
        return RES_PARERR;
    }
}