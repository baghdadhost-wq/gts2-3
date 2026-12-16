#include "flash.h"

#include <string.h>

#include "regs.h"

#define FL             0x40022000u
#define FL_KEYR        REG32(FL + 0x08)
#define FL_SR          REG32(FL + 0x10)
#define FL_CR          REG32(FL + 0x14)
#define FL_OPTR        REG32(FL + 0x20)

#define SR_EOP         (1u << 0)
#define SR_ERRORS      0x0000C3FAu        /* OPERR PROGERR WRPERR PGAERR SIZERR PGSERR MISERR FASTERR RDERR OPTVERR */
#define SR_BSY         (1u << 16)
#define CR_PG          (1u << 0)
#define CR_PER         (1u << 1)
#define CR_BKER        (1u << 11)
#define CR_STRT        (1u << 16)
#define CR_LOCK        (1u << 31)

#define FLASH_START    0x08000000u
#define BANK2_START    0x08100000u
#define TIMEOUT        5000000u

static int wait_idle(void)
{
    for (uint32_t t = 0; t < TIMEOUT; t++) {
        if (!(FL_SR & SR_BSY)) {
            uint32_t err = FL_SR & SR_ERRORS;
            FL_SR = err | SR_EOP;
            return err ? -2 : 0;
        }
    }
    return -1;
}

int flash_unlock(void)
{
    if (FL_CR & CR_LOCK) {
        FL_KEYR = 0x45670123u;
        FL_KEYR = 0xCDEF89ABu;
    }
    FL_SR = SR_ERRORS | SR_EOP;
    return (FL_CR & CR_LOCK) ? -1 : 0;
}

void flash_lock(void)
{
    FL_CR |= CR_LOCK;
}

static int dual_bank(void)
{
    return (FL_OPTR >> 22) & 1u;
}

uint32_t flash_page_size(void)
{
    return dual_bank() ? 0x1000u : 0x2000u;
}

uint32_t flash_rdp_level(void)
{
    return FL_OPTR & 0xFFu;
}

int flash_erase_page(uint32_t addr)
{
    uint32_t cr;
    if (dual_bank()) {
        uint32_t bank = addr >= BANK2_START;
        uint32_t page = (addr - (bank ? BANK2_START : FLASH_START)) / 0x1000u;
        cr = CR_PER | (page << 3) | (bank ? CR_BKER : 0u);
    } else {
        cr = CR_PER | (((addr - FLASH_START) / 0x2000u) << 3);
    }
    if (wait_idle() < -1) {
        /* a stale error was cleared */
    }
    FL_CR = cr;
    FL_CR = cr | CR_STRT;
    int rc = wait_idle();
    FL_CR &= ~(CR_PER | CR_BKER | (0xFFu << 3));
    return rc;
}

int flash_program(uint32_t addr, const void *data, uint32_t len)
{
    if ((addr & 7u) || (len & 7u)) {
        return -3;
    }
    const uint8_t *p = data;
    (void)wait_idle();
    FL_CR |= CR_PG;
    int rc = 0;
    for (uint32_t off = 0; off < len && rc == 0; off += 8) {
        uint32_t w[2];
        memcpy(w, p + off, 8);
        volatile uint32_t *dst = (volatile uint32_t *)(addr + off);
        dst[0] = w[0];
        dst[1] = w[1];
        rc = wait_idle();
        if (rc == 0 && (dst[0] != w[0] || dst[1] != w[1])) {
            rc = -4;                         /* read back differs: page not erased? */
        }
    }
    FL_CR &= ~CR_PG;
    return rc;
}
