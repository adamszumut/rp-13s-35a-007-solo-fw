/* spiflash.h — W25Q16 (16 Mbit = 2 MiB) SPI NOR driver.
 * SPI1: PA15=CS (kezi GPIO), PB3=SCK, PB4=MISO, PB5=MOSI (AF0), /16 (~500 kHz).
 * A SPI setup a stm32_fw/src/spidump.c-bol portolva (bizonyitott olvasas-ut). */
#ifndef SPIFLASH_H
#define SPIFLASH_H
#include <stdint.h>

#define SF_SIZE   0x200000u   /* 2 MiB */
#define SF_SECTOR 0x1000u     /* 4 KB torles-egyseg */
#define SF_PAGE   0x100u      /* 256 B program-egyseg */

int      sf_init(void);                 /* SPI1 + JEDEC; 0=OK (EF4015), -1 */
uint32_t sf_jedec(void);                /* pl. 0x00EF4015 */
void     sf_read(uint32_t addr, uint8_t *buf, uint32_t len);
int      sf_write(uint32_t addr, const uint8_t *buf, uint32_t len); /* laphataron is at */
int      sf_erase_sector(uint32_t addr);

#endif
