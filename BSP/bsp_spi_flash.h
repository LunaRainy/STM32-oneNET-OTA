#ifndef OTA_STORAGE_H
#define OTA_STORAGE_H
#include <stdint.h>

/* Return nonzero only on success. Test ports model the same erase geometry. */
const uint8_t *internal_at(uint32_t address);
int internal_erase(uint32_t page);
int internal_write(uint32_t address, const void *src, uint32_t bytes);
int nor_init(void);
int nor_erase(uint32_t sector);
int nor_read(uint32_t address, uint8_t *dst, uint32_t bytes);
int nor_write(uint32_t address, const uint8_t *src, uint32_t bytes);
#endif
