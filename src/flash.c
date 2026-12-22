/* flash.c — belso flash torles/programozas (F072, 16-bit). */
#include "regs.h"
#include "flash.h"

static void flash_unlock(void) {
    if (FLASH_CR & FLASH_CR_LOCK) {
        FLASH_KEYR = FLASH_KEY1;
        FLASH_KEYR = FLASH_KEY2;
    }
}
static void flash_lock(void) { FLASH_CR |= FLASH_CR_LOCK; }
static void flash_wait(void) { while (FLASH_SR & FLASH_SR_BSY) { } }

int flash_erase_page(uint32_t page_addr) {
    flash_unlock();
    flash_wait();
    FLASH_SR = FLASH_SR_EOP | FLASH_SR_PGERR | FLASH_SR_WRPRT; /* hibabitek torlese */
    FLASH_CR |= FLASH_CR_PER;
    FLASH_AR  = page_addr;
    FLASH_CR |= FLASH_CR_STRT;
    flash_wait();
    int err = (FLASH_SR & (FLASH_SR_PGERR | FLASH_SR_WRPRT)) ? -1 : 0;
    FLASH_SR = FLASH_SR_EOP;
    FLASH_CR &= ~FLASH_CR_PER;
    flash_lock();
    return err;
}

int flash_program(uint32_t addr, const void *data, uint32_t len) {
    const uint8_t *p = (const uint8_t *)data;
    flash_unlock();
    flash_wait();
    FLASH_SR = FLASH_SR_EOP | FLASH_SR_PGERR | FLASH_SR_WRPRT;
    FLASH_CR |= FLASH_CR_PG;
    int err = 0;
    for (uint32_t i = 0; i < len; i += 2) {
        uint16_t hw = (uint16_t)(p[i] | (p[i + 1] << 8));
        REG16(addr + i) = hw;
        flash_wait();
        if (FLASH_SR & (FLASH_SR_PGERR | FLASH_SR_WRPRT)) { err = -1; break; }
        FLASH_SR = FLASH_SR_EOP;
    }
    FLASH_CR &= ~FLASH_CR_PG;
    flash_lock();
    return err;
}
