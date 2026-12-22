/* flash.h — STM32F072 belso flash torles/iras (16-bites halfword).
 * A config ping-pong hasznalja (config.c). FIGYELEM: torles/iras alatt a
 * CPU a flash-bol nem olvas -> a magbol futo kod a muvelet vegeig megall. */
#ifndef FLASH_H
#define FLASH_H
#include <stdint.h>

int flash_erase_page(uint32_t page_addr);                 /* 0=OK */
int flash_program(uint32_t addr, const void *data, uint32_t len); /* len paros! 0=OK */

#endif
