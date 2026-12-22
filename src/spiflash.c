/* spiflash.c — W25Q16 SPI NOR (olvasas/iras/torles). */
#include "regs.h"
#include "spiflash.h"

#define SPI1_BASE  0x40013000u
#define SPI_CR1    REG32(SPI1_BASE + 0x00)
#define SPI_CR2    REG32(SPI1_BASE + 0x04)
#define SPI_SR     REG32(SPI1_BASE + 0x08)
#define SPI_DR8    (*(volatile uint8_t *)(SPI1_BASE + 0x0C))
#define RCC_SPI1EN (1u << 12)   /* APB2ENR */

#define CS_LOW()   gpio_set(GPIOA_BASE, 15, 0)
#define CS_HIGH()  gpio_set(GPIOA_BASE, 15, 1)

static uint8_t xfer(uint8_t d) {
    while (!(SPI_SR & (1u << 1))) { }   /* TXE */
    SPI_DR8 = d;
    while (!(SPI_SR & (1u << 0))) { }   /* RXNE */
    return SPI_DR8;
}
static void cmd_addr(uint8_t cmd, uint32_t a) {
    xfer(cmd); xfer((a >> 16) & 0xFF); xfer((a >> 8) & 0xFF); xfer(a & 0xFF);
}
static void wren(void)      { CS_LOW(); xfer(0x06); CS_HIGH(); }
static void wait_busy(void) { CS_LOW(); xfer(0x05); while (xfer(0xFF) & 0x01) { } CS_HIGH(); }

uint32_t sf_jedec(void) {
    CS_LOW();
    xfer(0x9F);
    uint8_t a = xfer(0xFF), b = xfer(0xFF), c = xfer(0xFF);
    CS_HIGH();
    return ((uint32_t)a << 16) | ((uint32_t)b << 8) | c;
}

int sf_init(void) {
    RCC_AHBENR  |= RCC_IOPAEN | RCC_IOPBEN;
    RCC_APB2ENR |= RCC_SPI1EN;
    gpio_af(GPIOB_BASE, 3, 0); gpio_af(GPIOB_BASE, 4, 0); gpio_af(GPIOB_BASE, 5, 0);
    gpio_mode(GPIOB_BASE, 3, 2); gpio_mode(GPIOB_BASE, 4, 2); gpio_mode(GPIOB_BASE, 5, 2);
    gpio_mode(GPIOA_BASE, 15, 1); CS_HIGH();         /* CS kezi GPIO */
    SPI_CR2 = (7u << 8) | (1u << 12);                /* DS=8bit, FRXTH */
    SPI_CR1 = (1u << 2) | (3u << 3) | (1u << 9) | (1u << 8); /* MSTR, BR=/16, SSM, SSI */
    SPI_CR1 |= (1u << 6);                            /* SPE */
    return (sf_jedec() == 0x00EF4015u) ? 0 : -1;     /* Winbond W25Q16 */
}

void sf_read(uint32_t addr, uint8_t *buf, uint32_t len) {
    CS_LOW();
    cmd_addr(0x03, addr);                            /* READ DATA, auto-inc */
    for (uint32_t i = 0; i < len; i++) buf[i] = xfer(0xFF);
    CS_HIGH();
}

int sf_erase_sector(uint32_t addr) {
    wren();
    CS_LOW(); cmd_addr(0x20, addr); CS_HIGH();       /* 4 KB sector erase */
    wait_busy();
    return 0;
}

int sf_write(uint32_t addr, const uint8_t *buf, uint32_t len) {
    while (len) {
        uint32_t page_off = addr & (SF_PAGE - 1);
        uint32_t chunk = SF_PAGE - page_off;
        if (chunk > len) chunk = len;
        wren();
        CS_LOW(); cmd_addr(0x02, addr);              /* PAGE PROGRAM */
        for (uint32_t i = 0; i < chunk; i++) xfer(buf[i]);
        CS_HIGH();
        wait_busy();
        addr += chunk; buf += chunk; len -= chunk;
    }
    return 0;
}
