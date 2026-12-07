#ifndef MICROSD_H
#define MICROSD_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "SPI_driver.h"

#define SD_PORT    spi0
#define PIN_MISO   16
#define PIN_CS     17
#define PIN_SCK    18
#define PIN_MOSI   19

bool sd_init(void);
bool sd_is_initialized(void);
bool sd_sync(void);
uint32_t sd_get_sector_count(void);

bool sd_read_blocks(uint8_t *buff, uint32_t sector, uint32_t count);
bool sd_write_blocks(const uint8_t *buff, uint32_t sector, uint32_t count);

#endif /* MICROSD_H */