/*
 * Internal flash programming (RM0432 section 3.3.7): unlock, page erase,
 * double-word programming. Page size and bank follow FLASH_OPTR.DBANK:
 * 4 KB pages in two 1 MB banks (DBANK = 1), 8 KB pages otherwise.
 */
#ifndef GTS2_BOOT_FLASH_H
#define GTS2_BOOT_FLASH_H

#include <stdint.h>

int flash_unlock(void);
void flash_lock(void);
uint32_t flash_page_size(void);
int flash_erase_page(uint32_t addr);                     /* addr: any address in the page */
int flash_program(uint32_t addr, const void *data, uint32_t len);   /* addr, len: multiples of 8 */
uint32_t flash_rdp_level(void);                          /* 0xAA = level 0 */

#endif
