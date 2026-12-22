/* regs.h — STM32F072CB regiszter-definiciok (csak amit hasznalunk).
 * Bare-metal, HAL nelkul. Ora: reset utani HSI 8 MHz (nincs PLL),
 * ezert PCLK1 = PCLK2 = 8 MHz. */
#ifndef REGS_H
#define REGS_H
#include <stdint.h>

#define REG32(a) (*(volatile uint32_t *)(a))
#define REG16(a) (*(volatile uint16_t *)(a))

/* ---------------- RCC ---------------- */
#define RCC_BASE     0x40021000u
#define RCC_CR       REG32(RCC_BASE + 0x00)
#define RCC_CFGR     REG32(RCC_BASE + 0x04)
#define RCC_AHBENR   REG32(RCC_BASE + 0x14)
#define RCC_APB2ENR  REG32(RCC_BASE + 0x18)
#define RCC_APB1ENR  REG32(RCC_BASE + 0x1C)
#define RCC_IOPAEN   (1u << 17)
#define RCC_IOPBEN   (1u << 18)
#define RCC_IOPCEN   (1u << 19)
#define RCC_IOPFEN   (1u << 22)
#define RCC_USART1EN (1u << 14)   /* APB2 */
#define RCC_CANEN    (1u << 25)   /* APB1 (bxCAN) */

/* ---------------- GPIO ---------------- */
#define GPIOA_BASE   0x48000000u
#define GPIOB_BASE   0x48000400u
#define GPIOC_BASE   0x48000800u
#define GPIOF_BASE   0x48001400u
#define GPIO_MODER(p)   REG32((p) + 0x00)
#define GPIO_OTYPER(p)  REG32((p) + 0x04)
#define GPIO_OSPEEDR(p) REG32((p) + 0x08)
#define GPIO_PUPDR(p)   REG32((p) + 0x0C)
#define GPIO_IDR(p)     REG32((p) + 0x10)
#define GPIO_ODR(p)     REG32((p) + 0x14)
#define GPIO_BSRR(p)    REG32((p) + 0x18)
#define GPIO_AFRL(p)    REG32((p) + 0x20)
#define GPIO_AFRH(p)    REG32((p) + 0x24)

/* mode: 0=input 1=output 2=AF 3=analog */
static inline void gpio_mode(uint32_t port, int pin, int mode) {
    GPIO_MODER(port) = (GPIO_MODER(port) & ~(3u << (pin * 2))) | ((uint32_t)mode << (pin * 2));
}
static inline void gpio_af(uint32_t port, int pin, int af) {
    if (pin < 8)
        GPIO_AFRL(port) = (GPIO_AFRL(port) & ~(0xFu << (pin * 4))) | ((uint32_t)af << (pin * 4));
    else
        GPIO_AFRH(port) = (GPIO_AFRH(port) & ~(0xFu << ((pin - 8) * 4))) | ((uint32_t)af << ((pin - 8) * 4));
}
static inline void gpio_set(uint32_t port, int pin, int hi) {
    GPIO_BSRR(port) = hi ? (1u << pin) : (1u << (pin + 16));
}
static inline int gpio_get(uint32_t port, int pin) { return (GPIO_IDR(port) >> pin) & 1u; }

/* ---------------- USART1 (debug TX = PA9, RX = PA10, AF1) ---------------- */
#define USART1_BASE  0x40013800u
#define USART_CR1    REG32(USART1_BASE + 0x00)
#define USART_BRR    REG32(USART1_BASE + 0x0C)
#define USART_ISR    REG32(USART1_BASE + 0x1C)
#define USART_ICR    REG32(USART1_BASE + 0x20)
#define USART_RDR    REG32(USART1_BASE + 0x24)
#define USART_TDR    REG32(USART1_BASE + 0x28)
#define USART_UE     (1u << 0)
#define USART_RE     (1u << 2)
#define USART_TE     (1u << 3)
#define USART_RXNE   (1u << 5)
#define USART_TXE    (1u << 7)
#define USART_TC     (1u << 6)
#define USART_ORE    (1u << 3)   /* ISR: overrun */
#define USART_ORECF  (1u << 3)   /* ICR: overrun torles */

/* ---------------- SysTick ---------------- */
#define STK_CTRL     REG32(0xE000E010u)
#define STK_LOAD     REG32(0xE000E014u)
#define STK_VAL      REG32(0xE000E018u)
#define STK_ENABLE   (1u << 0)
#define STK_TICKINT  (1u << 1)
#define STK_CLKSRC   (1u << 2)   /* processzor-ora (HSI 8 MHz) */

/* ---------------- FLASH (belso) ---------------- */
#define FLASH_IF_BASE 0x40022000u
#define FLASH_ACR     REG32(FLASH_IF_BASE + 0x00)
#define FLASH_KEYR    REG32(FLASH_IF_BASE + 0x04)
#define FLASH_SR      REG32(FLASH_IF_BASE + 0x0C)
#define FLASH_CR      REG32(FLASH_IF_BASE + 0x10)
#define FLASH_AR      REG32(FLASH_IF_BASE + 0x14)
#define FLASH_SR_BSY    (1u << 0)
#define FLASH_SR_PGERR  (1u << 2)
#define FLASH_SR_WRPRT  (1u << 4)
#define FLASH_SR_EOP    (1u << 5)
#define FLASH_CR_PG     (1u << 0)
#define FLASH_CR_PER    (1u << 1)
#define FLASH_CR_STRT   (1u << 6)
#define FLASH_CR_LOCK   (1u << 7)
#define FLASH_KEY1      0x45670123u
#define FLASH_KEY2      0xCDEF89ABu
#define FLASH_PAGE_SIZE 2048u     /* F072: 2 KB/lap */

/* ---------------- bxCAN (CAN1) ---------------- */
#define CAN1_BASE   0x40006400u
#define CAN_MCR     REG32(CAN1_BASE + 0x000)
#define CAN_MSR     REG32(CAN1_BASE + 0x004)
#define CAN_TSR     REG32(CAN1_BASE + 0x008)
#define CAN_RF0R    REG32(CAN1_BASE + 0x00C)
#define CAN_BTR     REG32(CAN1_BASE + 0x01C)
#define CAN_TI0R    REG32(CAN1_BASE + 0x180)
#define CAN_TDT0R   REG32(CAN1_BASE + 0x184)
#define CAN_TDL0R   REG32(CAN1_BASE + 0x188)
#define CAN_TDH0R   REG32(CAN1_BASE + 0x18C)
#define CAN_RI0R    REG32(CAN1_BASE + 0x1B0)
#define CAN_RDT0R   REG32(CAN1_BASE + 0x1B4)
#define CAN_RDL0R   REG32(CAN1_BASE + 0x1B8)
#define CAN_RDH0R   REG32(CAN1_BASE + 0x1BC)
#define CAN_FMR     REG32(CAN1_BASE + 0x200)
#define CAN_FM1R    REG32(CAN1_BASE + 0x204)
#define CAN_FS1R    REG32(CAN1_BASE + 0x20C)
#define CAN_FFA1R   REG32(CAN1_BASE + 0x214)
#define CAN_FA1R    REG32(CAN1_BASE + 0x21C)
#define CAN_F0R1    REG32(CAN1_BASE + 0x240)
#define CAN_F0R2    REG32(CAN1_BASE + 0x244)
#define CAN_MCR_INRQ  (1u << 0)
#define CAN_MCR_SLEEP (1u << 1)
#define CAN_MCR_NART  (1u << 4)
#define CAN_MCR_ABOM  (1u << 6)
#define CAN_MSR_INAK  (1u << 0)
#define CAN_MSR_SLAK  (1u << 1)
#define CAN_TSR_TME0  (1u << 26)
#define CAN_TI0R_TXRQ (1u << 0)
#define CAN_TI0R_IDE  (1u << 2)
#define CAN_RF0R_FMP0 (3u << 0)
#define CAN_RF0R_RFOM0 (1u << 5)
#define CAN_BTR_LBKM  (1u << 30)  /* loopback (self-test) */
#define CAN_BTR_SILM  (1u << 31)  /* silent */

#endif /* REGS_H */
