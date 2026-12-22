/* i2c.c — STM32F0 I2C1 (uj periferia: TIMINGR/ISR/TXDR/RXDR), pollozott. */
#include "regs.h"
#include "i2c.h"

#define I2C1_BASE   0x40005400u
#define I2C_CR1     REG32(I2C1_BASE + 0x00)
#define I2C_CR2     REG32(I2C1_BASE + 0x04)
#define I2C_TIMINGR REG32(I2C1_BASE + 0x10)
#define I2C_ISR     REG32(I2C1_BASE + 0x18)
#define I2C_ICR     REG32(I2C1_BASE + 0x1C)
#define I2C_RXDR    REG32(I2C1_BASE + 0x24)
#define I2C_TXDR    REG32(I2C1_BASE + 0x28)
#define CR1_PE      (1u << 0)
#define ISR_TXIS    (1u << 1)
#define ISR_RXNE    (1u << 2)
#define ISR_STOPF   (1u << 5)
#define ISR_NACKF   (1u << 4)
#define ISR_TC      (1u << 6)
#define ISR_BUSY    (1u << 15)
#define ICR_NACKCF  (1u << 4)
#define ICR_STOPCF  (1u << 5)
#define CR2_RD_WRN  (1u << 10)
#define CR2_START   (1u << 13)
#define CR2_STOP    (1u << 14)
#define CR2_AUTOEND (1u << 25)
#define RCC_I2C1EN  (1u << 21)      /* RCC_APB1ENR */
#define TIMING_100K 0x10420F13u     /* 100 kHz @ 8 MHz HSI (bringup.c igazolta) */
#define TMO         200000u

void i2c_init(void) {
    RCC_AHBENR  |= RCC_IOPBEN;
    RCC_APB1ENR |= RCC_I2C1EN;
    /* PB6=SCL, PB7=SDA: AF1, open-drain, pull-up */
    gpio_af(GPIOB_BASE, 6, 1);  gpio_af(GPIOB_BASE, 7, 1);
    gpio_mode(GPIOB_BASE, 6, 2); gpio_mode(GPIOB_BASE, 7, 2);
    GPIO_OTYPER(GPIOB_BASE) |= (1u << 6) | (1u << 7);
    GPIO_PUPDR(GPIOB_BASE) = (GPIO_PUPDR(GPIOB_BASE) & ~((3u << (6 * 2)) | (3u << (7 * 2))))
                           | (1u << (6 * 2)) | (1u << (7 * 2));
    I2C_CR1 &= ~CR1_PE;
    I2C_TIMINGR = TIMING_100K;
    I2C_CR1 |= CR1_PE;
}

static int wait_isr(uint32_t flag) {
    for (uint32_t i = 0; i < TMO; i++) {
        uint32_t s = I2C_ISR;
        if (s & flag) return 0;
        if (s & ISR_NACKF) return -1;
    }
    return -1;
}
static void wait_stop(void) {
    for (uint32_t i = 0; i < TMO; i++) if (I2C_ISR & ISR_STOPF) break;
}

int i2c_tx(uint8_t addr7, const uint8_t *d, int n) {
    for (uint32_t i = 0; (I2C_ISR & ISR_BUSY) && i < TMO; i++) { }
    I2C_ICR = ICR_NACKCF | ICR_STOPCF;
    I2C_CR2 = ((uint32_t)addr7 << 1) | ((uint32_t)n << 16) | CR2_AUTOEND | CR2_START;
    for (int i = 0; i < n; i++) {
        if (wait_isr(ISR_TXIS)) { I2C_ICR = ICR_NACKCF | ICR_STOPCF; return -1; }
        I2C_TXDR = d[i];
    }
    wait_stop();
    int nack = (I2C_ISR & ISR_NACKF) ? -1 : 0;
    I2C_ICR = ICR_STOPCF | ICR_NACKCF;
    return nack;
}

int i2c_rx_reg(uint8_t addr7, uint8_t reg, uint8_t *v) {
    for (uint32_t i = 0; (I2C_ISR & ISR_BUSY) && i < TMO; i++) { }
    I2C_ICR = ICR_NACKCF | ICR_STOPCF;
    /* 1) regiszter-cim kiirasa AUTOEND nelkul (ismetelt starthoz) */
    I2C_CR2 = ((uint32_t)addr7 << 1) | (1u << 16) | CR2_START;
    if (wait_isr(ISR_TXIS)) { I2C_CR2 |= CR2_STOP; I2C_ICR = ICR_NACKCF | ICR_STOPCF; return -1; }
    I2C_TXDR = reg;
    if (wait_isr(ISR_TC))   { I2C_CR2 |= CR2_STOP; I2C_ICR = ICR_NACKCF | ICR_STOPCF; return -1; }
    /* 2) 1 bajt olvasas ismetelt START + AUTOEND */
    I2C_CR2 = ((uint32_t)addr7 << 1) | (1u << 16) | CR2_RD_WRN | CR2_AUTOEND | CR2_START;
    if (wait_isr(ISR_RXNE)) { I2C_ICR = ICR_NACKCF | ICR_STOPCF; return -1; }
    *v = (uint8_t)I2C_RXDR;
    wait_stop();
    I2C_ICR = ICR_STOPCF | ICR_NACKCF;
    return 0;
}
