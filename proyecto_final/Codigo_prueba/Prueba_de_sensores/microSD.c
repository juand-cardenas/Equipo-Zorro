#include "microSD.h"
#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "hardware/timer.h"

/* Comandos estándar SD en modo SPI */
#define CMD0    (0u)            /* GO_IDLE_STATE */
#define CMD8    (8u)            /* SEND_IF_COND */
#define CMD9    (9u)            /* SEND_CSD */
#define CMD12   (12u)           /* STOP_TRANSMISSION */
#define CMD16   (16u)           /* SET_BLOCKLEN */
#define CMD17   (17u)           /* READ_SINGLE_BLOCK */
#define CMD18   (18u)           /* READ_MULTIPLE_BLOCK */
#define CMD24   (24u)           /* WRITE_BLOCK */
#define CMD25   (25u)           /* WRITE_MULTIPLE_BLOCK */
#define CMD55   (55u)           /* APP_CMD */
#define CMD58   (58u)           /* READ_OCR */
#define ACMD41  (0x80u | 41u)   /* SD_SEND_OP_COND */

static bool g_sd_ready = false;
static bool g_is_sdhc  = false;

static inline void sd_cs_low(void)  { gpio_put(PIN_CS, 0); }
static inline void sd_cs_high(void) { gpio_put(PIN_CS, 1); }

static uint8_t sd_spi_xfer(uint8_t data) {
    uint8_t rx = 0xFFu;
    if (spi_drv_transfer(SD_PORT, SPI_DRV_CS_NONE, &data, &rx, 1u, NULL) != SPI_DRV_OK) {
        return 0xFFu;
    }
    while (spi_drv_is_busy(SD_PORT)) {
        __wfi();
    }
    return rx;
}

static bool sd_spi_read_block_512(uint8_t *buf) {
    if (spi_drv_transfer(SD_PORT, SPI_DRV_CS_NONE, NULL, buf, 512u, NULL) != SPI_DRV_OK) {
        return false;
    }
    while (spi_drv_is_busy(SD_PORT)) {
        __wfi();
    }
    return true;
}

static bool sd_spi_write_block_512(const uint8_t *buf) {
    if (spi_drv_transfer(SD_PORT, SPI_DRV_CS_NONE, buf, NULL, 512u, NULL) != SPI_DRV_OK) {
        return false;
    }
    while (spi_drv_is_busy(SD_PORT)) {
        __wfi();
    }
    return true;
}

static bool sd_wait_ready(uint32_t timeout_ms) {
    uint32_t t0 = time_us_32();
    while ((time_us_32() - t0) < (timeout_ms * 1000u)) {
        if (sd_spi_xfer(0xFFu) == 0xFFu) {
            return true;
        }
    }
    return false;
}

static void sd_deselect(void) {
    sd_cs_high();
    (void)sd_spi_xfer(0xFFu); /* 8 pulsos extra para liberar MISO */
}

static bool sd_select(void) {
    sd_cs_low();
    (void)sd_spi_xfer(0xFFu);
    if (sd_wait_ready(500u)) {
        return true;
    }
    sd_deselect();
    return false;
}

static uint8_t sd_send_cmd(uint8_t cmd, uint32_t arg) {
    if (cmd & 0x80u) {
        cmd &= 0x7Fu;
        uint8_t res = sd_send_cmd(CMD55, 0u);
        if (res > 1u) {
            return res;
        }
    }

    if (cmd != CMD12) {
        sd_deselect();
        if (!sd_select()) {
            return 0xFFu;
        }
    }

    uint8_t crc = 0x01u;
    if (cmd == CMD0) crc = 0x95u;
    if (cmd == CMD8) crc = 0x87u;

    uint8_t pkt[6] = {
        (uint8_t)(0x40u | cmd),
        (uint8_t)(arg >> 24),
        (uint8_t)(arg >> 16),
        (uint8_t)(arg >> 8),
        (uint8_t)arg,
        crc
    };

    for (uint8_t i = 0u; i < 6u; i++) {
        (void)sd_spi_xfer(pkt[i]);
    }

    if (cmd == CMD12) {
        (void)sd_spi_xfer(0xFFu); /* Descartar byte de relleno tras CMD12 */
    }

    uint8_t r1 = 0xFFu;
    for (uint8_t n = 0u; n < 10u; n++) {
        r1 = sd_spi_xfer(0xFFu);
        if ((r1 & 0x80u) == 0u) {
            break;
        }
    }
    return r1;
}

static bool sd_wait_data_token(uint8_t token, uint32_t timeout_ms) {
    uint32_t t0 = time_us_32();
    while ((time_us_32() - t0) < (timeout_ms * 1000u)) {
        uint8_t b = sd_spi_xfer(0xFFu);
        if (b == token) {
            return true;
        }
        if (b != 0xFFu) {
            return false; /* Token de error de la tarjeta */
        }
    }
    return false;
}

bool sd_init(void) {
    g_sd_ready = false;
    g_is_sdhc  = false;

    /* Arranque obligatorio a <= 400 kHz */
    if (!spi_drv_init(SD_PORT, PIN_SCK, PIN_MOSI, PIN_MISO, 400u * 1000u)) {
        return false;
    }
    gpio_pull_up(PIN_MISO);
    spi_drv_cs_init(PIN_CS);

    /* >= 80 pulsos de reloj con CS en alto para despertar la tarjeta */
    sd_cs_high();
    for (uint8_t i = 0u; i < 10u; i++) {
        (void)sd_spi_xfer(0xFFu);
    }

    /* 1. Entrar en modo SPI (CMD0) */
    if (sd_send_cmd(CMD0, 0u) != 0x01u) {
        sd_deselect();
        return false;
    }

    /* 2. Verificar voltaje y versión (CMD8) */
    uint32_t t0 = time_us_32();
    if (sd_send_cmd(CMD8, 0x000001AAu) == 0x01u) {
        uint8_t ocr[4];
        for (uint8_t i = 0u; i < 4u; i++) ocr[i] = sd_spi_xfer(0xFFu);

        if ((ocr[2] != 0x01u) || (ocr[3] != 0xAAu)) {
            sd_deselect();
            return false;
        }

        /* Esperar fin de inicialización interna con soporte SDHC (HCS = 1) */
        while ((time_us_32() - t0) < 1000000u) {
            if (sd_send_cmd(ACMD41, 0x40000000u) == 0x00u) {
                break;
            }
        }
        if ((time_us_32() - t0) >= 1000000u) {
            sd_deselect();
            return false;
        }

        /* Leer CCS en OCR para saber si usa direccionamiento por bloque (SDHC) */
        if (sd_send_cmd(CMD58, 0u) == 0x00u) {
            uint8_t ccs = sd_spi_xfer(0xFFu);
            for (uint8_t i = 0u; i < 3u; i++) (void)sd_spi_xfer(0xFFu);
            g_is_sdhc = ((ccs & 0x40u) != 0u);
        }
    } else {
        /* Tarjeta SD v1.x */
        while ((time_us_32() - t0) < 1000000u) {
            if (sd_send_cmd(ACMD41, 0u) == 0x00u) {
                break;
            }
        }
        if ((time_us_32() - t0) >= 1000000u) {
            sd_deselect();
            return false;
        }
    }

    /* Si no es SDHC, fijar tamaño de bloque en 512 bytes */
    if (!g_is_sdhc) {
        if (sd_send_cmd(CMD16, 512u) != 0x00u) {
            sd_deselect();
            return false;
        }
    }

    sd_deselect();

    /* Subir reloj a 4 MHz (seguro para modo por interrupciones) */
    spi_set_baudrate(SD_PORT, 4000u * 1000u);
    g_sd_ready = true;
    return true;
}

bool sd_is_initialized(void) {
    return g_sd_ready;
}

bool sd_sync(void) {
    if (!g_sd_ready) return false;
    bool ok = sd_select();
    sd_deselect();
    return ok;
}

uint32_t sd_get_sector_count(void) {
    if (!g_sd_ready || (sd_send_cmd(CMD9, 0u) != 0x00u) || !sd_wait_data_token(0xFEu, 200u)) {
        sd_deselect();
        return 0u;
    }

    uint8_t csd[16];
    for (uint8_t i = 0u; i < 16u; i++) csd[i] = sd_spi_xfer(0xFFu);
    (void)sd_spi_xfer(0xFFu);
    (void)sd_spi_xfer(0xFFu);
    sd_deselect();

    if ((csd[0] >> 6) == 1u) {
        /* CSD versión 2.0 (SDHC/SDXC) */
        uint32_t csize = ((uint32_t)(csd[7] & 0x3Fu) << 16) |
                         ((uint32_t)csd[8] << 8) |
                         (uint32_t)csd[9];
        return (csize + 1u) << 10;
    }
    return 0u;
}

bool sd_read_blocks(uint8_t *buff, uint32_t sector, uint32_t count) {
    if (!g_sd_ready || (buff == NULL) || (count == 0u)) {
        return false;
    }

    uint32_t addr = g_is_sdhc ? sector : (sector * 512u);
    uint8_t cmd   = (count == 1u) ? CMD17 : CMD18;

    if (sd_send_cmd(cmd, addr) != 0x00u) {
        sd_deselect();
        return false;
    }

    for (uint32_t i = 0u; i < count; i++) {
        if (!sd_wait_data_token(0xFEu, 200u) || !sd_spi_read_block_512(buff + (i * 512u))) {
            sd_deselect();
            return false;
        }
        (void)sd_spi_xfer(0xFFu); /* CRC byte 1 */
        (void)sd_spi_xfer(0xFFu); /* CRC byte 2 */
    }

    if (count > 1u) {
        (void)sd_send_cmd(CMD12, 0u);
    }

    sd_deselect();
    return true;
}

bool sd_write_blocks(const uint8_t *buff, uint32_t sector, uint32_t count) {
    if (!g_sd_ready || (buff == NULL) || (count == 0u)) {
        return false;
    }

    uint32_t addr = g_is_sdhc ? sector : (sector * 512u);
    uint8_t cmd   = (count == 1u) ? CMD24 : CMD25;
    uint8_t token = (count == 1u) ? 0xFEu : 0xFCu;

    if (sd_send_cmd(cmd, addr) != 0x00u) {
        sd_deselect();
        return false;
    }

    for (uint32_t i = 0u; i < count; i++) {
        if (!sd_wait_ready(500u)) {
            sd_deselect();
            return false;
        }

        (void)sd_spi_xfer(token);
        if (!sd_spi_write_block_512(buff + (i * 512u))) {
            sd_deselect();
            return false;
        }
        (void)sd_spi_xfer(0xFFu); /* CRC dummy 1 */
        (void)sd_spi_xfer(0xFFu); /* CRC dummy 2 */

        uint8_t resp = sd_spi_xfer(0xFFu);
        if ((resp & 0x1Fu) != 0x05u) {
            sd_deselect();
            return false; /* Bloque rechazado por la tarjeta */
        }
    }

    if (count > 1u) {
        if (!sd_wait_ready(500u)) {
            sd_deselect();
            return false;
        }
        (void)sd_spi_xfer(0xFDu); /* Token Stop Tran */
    }

    bool ok = sd_wait_ready(500u);
    sd_deselect();
    return ok;
}