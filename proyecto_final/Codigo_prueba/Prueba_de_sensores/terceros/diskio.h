/**
 * @file diskio.h
 * @brief Interfaz de bajo nivel de acceso a disco (Disk I/O) para la librería FatFs.
 *
 * @details Define los tipos de estado (@ref DSTATUS), códigos de resultado (@ref DRESULT),
 * comandos de control (@c ioctl) y prototipos de las funciones puente entre el sistema de
 * archivos FatFs y el almacenamiento físico (tarjeta microSD). Basado en FatFs de ChaN (2025).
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

/*-----------------------------------------------------------------------/
/  Low level disk interface modlue include file   (C)ChaN, 2025          /
/-----------------------------------------------------------------------*/

#ifndef _DISKIO_DEFINED
#define _DISKIO_DEFINED

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Tipo de dato que representa los bits de estado de una unidad física. */
/* Status of Disk Functions */
typedef BYTE	DSTATUS;

/**
 * @enum DRESULT
 * @brief Códigos de resultado devueltos por las operaciones de lectura, escritura y control de disco.
 */
/* Results of Disk Functions */
typedef enum {
	RES_OK = 0,		/**< 0: Operación completada con éxito. */
	RES_ERROR,		/**< 1: Error irrecuperable de lectura/escritura en el medio. */
	RES_WRPRT,		/**< 2: El medio físico está protegido contra escritura. */
	RES_NOTRDY,		/**< 3: La unidad no está inicializada o no está lista. */
	RES_PARERR		/**< 4: Parámetro inválido proporcionado a la función. */
} DRESULT;


/*---------------------------------------*/
/* Prototypes for disk control functions */

/**
 * @brief Inicializa la unidad de almacenamiento físico especificada.
 *
 * @param[in] pdrv Número de unidad física (0 para la tarjeta microSD principal).
 * @return Máscara de estado @ref DSTATUS (0 si la inicialización fue exitosa).
 */
DSTATUS disk_initialize (BYTE pdrv);

/**
 * @brief Consulta el estado actual de la unidad de almacenamiento físico.
 *
 * @param[in] pdrv Número de unidad física (0 para la tarjeta microSD principal).
 * @return Máscara de estado @ref DSTATUS (0 si está lista, o bits @c STA_* en caso contrario).
 */
DSTATUS disk_status (BYTE pdrv);

/**
 * @brief Lee uno o varios sectores desde la unidad física hacia un búfer en RAM.
 *
 * @param[in] pdrv Número de unidad física.
 * @param[out] buff Puntero al búfer donde se almacenarán los datos leídos.
 * @param[in] sector Dirección lógica inicial del sector (LBA).
 * @param[in] count Cantidad de sectores consecutivos a leer.
 * @return Código de resultado @ref DRESULT.
 */
DRESULT disk_read (BYTE pdrv, BYTE* buff, LBA_t sector, UINT count);

/**
 * @brief Escribe uno o varios sectores desde un búfer en RAM hacia la unidad física.
 *
 * @param[in] pdrv Número de unidad física.
 * @param[in] buff Puntero al búfer con los datos a escribir.
 * @param[in] sector Dirección lógica inicial del sector (LBA).
 * @param[in] count Cantidad de sectores consecutivos a escribir.
 * @return Código de resultado @ref DRESULT.
 */
DRESULT disk_write (BYTE pdrv, const BYTE* buff, LBA_t sector, UINT count);

/**
 * @brief Ejecuta comandos de control y consulta de parámetros específicos del dispositivo.
 *
 * @param[in] pdrv Número de unidad física.
 * @param[in] cmd Código del comando de control (ej. @ref CTRL_SYNC, @ref GET_SECTOR_COUNT).
 * @param[in,out] buff Puntero genérico para entrada o salida de datos según el comando @p cmd.
 * @return Código de resultado @ref DRESULT.
 */
DRESULT disk_ioctl (BYTE pdrv, BYTE cmd, void* buff);


/* Disk Status Bits (DSTATUS) */

/** @brief Bit de estado: Unidad no inicializada. */
#define STA_NOINIT		0x01	/* Drive not initialized */

/** @brief Bit de estado: No hay medio físico insertado en la unidad. */
#define STA_NODISK		0x02	/* No medium in the drive */

/** @brief Bit de estado: Medio protegido contra escritura. */
#define STA_PROTECT		0x04	/* Write protected */


/* Command code for disk_ioctrl fucntion */

/* Generic command (Used by FatFs) */

/** @brief Comando genérico: Completa procesos de escritura pendientes y sincroniza caché. */
#define CTRL_SYNC			0	/* Complete pending write process (needed at FF_FS_READONLY == 0) */

/** @brief Comando genérico: Obtiene el número total de sectores disponibles en el medio. */
#define GET_SECTOR_COUNT	1	/* Get media size (needed at FF_USE_MKFS == 1) */

/** @brief Comando genérico: Obtiene el tamaño en bytes de cada sector (512 bytes para SD). */
#define GET_SECTOR_SIZE		2	/* Get sector size (needed at FF_MAX_SS != FF_MIN_SS) */

/** @brief Comando genérico: Obtiene el tamaño de bloque de borrado en unidades de sector. */
#define GET_BLOCK_SIZE		3	/* Get erase block size (needed at FF_USE_MKFS == 1) */

/** @brief Comando genérico: Informa al dispositivo que un rango de sectores ya no se utiliza. */
#define CTRL_TRIM			4	/* Inform device that the data on the block of sectors is no longer used (needed at FF_USE_TRIM == 1) */

/* Generic command (Not used by FatFs) */

/** @brief Comando genérico: Obtiene o establece el estado de energía del dispositivo. */
#define CTRL_POWER			5	/* Get/Set power status */

/** @brief Comando genérico: Bloquea o desbloquea la extracción física del medio. */
#define CTRL_LOCK			6	/* Lock/Unlock media removal */

/** @brief Comando genérico: Expulsa el medio de almacenamiento. */
#define CTRL_EJECT			7	/* Eject media */

/** @brief Comando genérico: Crea un formato físico en el medio. */
#define CTRL_FORMAT			8	/* Create physical format on the media */

/* MMC/SDC specific ioctl command (Not used by FatFs) */

/** @brief Comando específico MMC/SD: Obtiene el tipo de tarjeta. */
#define MMC_GET_TYPE		10	/* Get card type */

/** @brief Comando específico MMC/SD: Lee el registro CSD (Card-Specific Data). */
#define MMC_GET_CSD			11	/* Get CSD */

/** @brief Comando específico MMC/SD: Lee el registro CID (Card Identification). */
#define MMC_GET_CID			12	/* Get CID */

/** @brief Comando específico MMC/SD: Lee el registro OCR (Operation Conditions Register). */
#define MMC_GET_OCR			13	/* Get OCR */

/** @brief Comando específico MMC/SD: Obtiene el registro SD Status. */
#define MMC_GET_SDSTAT		14	/* Get SD status */

/** @brief Comando específico SD iSDIO: Lee datos de un registro iSDIO. */
#define ISDIO_READ			55	/* Read data form SD iSDIO register */

/** @brief Comando específico SD iSDIO: Escribe datos en un registro iSDIO. */
#define ISDIO_WRITE			56	/* Write data to SD iSDIO register */

/** @brief Comando específico SD iSDIO: Escribe datos con máscara en un registro iSDIO. */
#define ISDIO_MRITE			57	/* Masked write data to SD iSDIO register */

/* ATA/CF specific ioctl command (Not used by FatFs) */

/** @brief Comando específico ATA/CF: Obtiene la revisión de firmware. */
#define ATA_GET_REV			20	/* Get F/W revision */

/** @brief Comando específico ATA/CF: Obtiene el nombre del modelo. */
#define ATA_GET_MODEL		21	/* Get model name */

/** @brief Comando específico ATA/CF: Obtiene el número de serie. */
#define ATA_GET_SN			22	/* Get serial number */

#ifdef __cplusplus
}
#endif

#endif