/* Page erase, 64-bit write and safe read of a data area in STM32G47x/G48x flash, in both DBANK modes. */
#ifndef G4_FLASH_H
#define G4_FLASH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The only area this module may change. Take both from linker symbols. Aligned to 4 KB. */
typedef struct {
    uint32_t start;
    uint32_t end;   /* First address after the area */
} g4_flash_area_t;

uint32_t g4_flash_page_size(void);
bool     g4_flash_erase_page(const g4_flash_area_t *area, uint32_t addr);
bool     g4_flash_write(const g4_flash_area_t *area, uint32_t addr, const uint64_t *data, size_t count);
bool     g4_flash_read(uint32_t addr, uint64_t *out); /* false: uncorrectable ECC error */

#endif
