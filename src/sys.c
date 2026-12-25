/* sys.c — ora/ido, debug-UART, LED-ek. HSI 8 MHz. */
#include "regs.h"
#include "sys.h"
#include "pwr.h"   /* pwr_rail_on(): a status-RGB-LED-ek az 5V-railrol mennek */

static volatile uint32_t g_ms = 0;

void SysTick_Handler(void) { g_ms++; }

uint32_t millis(void) { return g_ms; }

static uint32_t g_sleep_s = 0;
uint32_t uptime_s(void) { return g_ms / 1000u + g_sleep_s; }
void sys_add_sleep_s(uint32_t s) { g_sleep_s += s; }
uint32_t sys_slept_s(void) { return g_sleep_s; }

/* --- szinkronizalt ido (ESP unix + SysTick) --- */
static volatile uint32_t g_epoch_base = 0;
static volatile int      g_time_valid = 0;
void time_set_unix(uint32_t unix) { g_epoch_base = unix - (g_ms / 1000u); g_time_valid = 1; }
uint32_t time_now_unix(void) { return g_time_valid ? (g_epoch_base + g_ms / 1000u) : 0u; }
int time_valid(void) { return g_time_valid; }

void delay_ms(uint32_t ms) {
    uint32_t t0 = g_ms;
    while ((g_ms - t0) < ms) { __asm__ volatile("nop"); }
}

static int g_uart_on = 0;
int uart_on(void) { return g_uart_on; }

void uart_putc(char c) {
    if (!g_uart_on) return;               /* nincs adapter -> no-op */
    while (!(USART_ISR & USART_TXE)) { }
    USART_TDR = (uint32_t)(uint8_t)c;
}
void uart_puts(const char *s) { while (*s) uart_putc(*s++); }

/* STOP elott: megvarja, mig az utolso bajt is kiment (kulonben az alvas levagja a sort). */
void uart_flush(void) {
    if (!g_uart_on) return;
    for (uint32_t n = 0; n < 200000u && !(USART_ISR & USART_TC); n++) { }
}

void uart_u32(uint32_t v) {
    char buf[12]; int i = 0;
    do { buf[i++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (i) uart_putc(buf[--i]);
}
void uart_hex32(uint32_t v) {
    static const char hx[] = "0123456789ABCDEF";
    uart_putc('0'); uart_putc('x');
    for (int i = 28; i >= 0; i -= 4) uart_putc(hx[(v >> i) & 0xF]);
}
void uart_hex8(uint32_t v) {
    static const char hx[] = "0123456789ABCDEF";
    uart_putc(hx[(v >> 4) & 0xF]); uart_putc(hx[v & 0xF]);
}

/* --- RX (PA10, nem-blokkolo parancskonzol) --- */
int uart_rx_ready(void) { if (!g_uart_on) return 0; return (USART_ISR & USART_RXNE) != 0; }
int uart_getc_nb(void) {
    if (!g_uart_on) return -1;
    if (USART_ISR & USART_ORE) USART_ICR = USART_ORECF;   /* overrun torles */
    if (!(USART_ISR & USART_RXNE)) return -1;
    return (int)(USART_RDR & 0xFFu);
}

/* A status-RGB-LED-ek (PF1=zold, PB0=kek, PB8=piros) az 5V-railrol (PC14) mennek
 * (user, 2026-12-21) -> rail KI mellett NEM hajtjuk oket (no-op).
 * AKTIV-ALACSONY (kozos-anodos): a pin LOW gyujt, HIGH olt (user, 2026-12-21) -> invertalunk. */
void led_green_toggle(void) { if (!pwr_rail_on()) return; GPIO_ODR(GPIOF_BASE) ^= (1u << 1); }
void led_set(int green, int blue, int red) {
    if (!pwr_rail_on()) return;
    gpio_set(GPIOF_BASE, 1, green ? 0 : 1);   /* aktiv-alacsony: 1=gyujt -> pin LOW */
    gpio_set(GPIOB_BASE, 0, blue  ? 0 : 1);
    gpio_set(GPIOB_BASE, 8, red   ? 0 : 1);
    gpio_mode(GPIOF_BASE, 1, 1);              /* led_release() utan ujra kimenet */
    gpio_mode(GPIOB_BASE, 0, 1);
    gpio_mode(GPIOB_BASE, 8, 1);
}
/* Rail-KI elott: a LED-labak analog (nagyimpedancias) modba -> nem hajtunk
 * a tapolatlan 5V-domenbe, es STOP-ban sem folyik rajtuk aram. */
void led_release(void) {
    gpio_mode(GPIOF_BASE, 1, 3);
    gpio_mode(GPIOB_BASE, 0, 3);
    gpio_mode(GPIOB_BASE, 8, 3);
}

void sys_init(void) {
    /* perifeeria-orak: GPIOA/B/C/F + USART1 */
    RCC_AHBENR  |= RCC_IOPAEN | RCC_IOPBEN | RCC_IOPCEN | RCC_IOPFEN;
    RCC_APB2ENR |= RCC_USART1EN;

    /* LED-ek kimenetre (PF1, PB0, PB8) + boot-allapot OLTVA (aktiv-alacsony -> pin HIGH) */
    gpio_mode(GPIOF_BASE, 1, 1);
    gpio_mode(GPIOB_BASE, 0, 1);
    gpio_mode(GPIOB_BASE, 8, 1);
    gpio_set(GPIOF_BASE, 1, 1);
    gpio_set(GPIOB_BASE, 0, 1);
    gpio_set(GPIOB_BASE, 8, 1);

    /* UART alapbol KI: PA9 analog, PA10 bemenet pull-down-nal (adapter-erzekeles). */
    uart_enable(0);

    /* SysTick 1 ms: 8 MHz / 1000 = 8000 */
    STK_LOAD = 8000u - 1u;
    STK_VAL  = 0;
    STK_CTRL = STK_CLKSRC | STK_TICKINT | STK_ENABLE;
}

/* --- UART csak akkor, ha van adapter ---
 * A vegleges panelon az USB-UART nincs beforrasztva. Erzekeles: PA10 (RX) belso
 * pull-down-nal; egy rakotott adapter TX-e nyugalomban HIGH-ra huzza -> van adapter.
 * Adapter nelkul: PA9 analog (nem hajtunk semmit), USART ora KI. */
void uart_enable(int on) {
    if (on) {
        RCC_APB2ENR |= RCC_USART1EN;
        gpio_mode(GPIOA_BASE, 9, 2);  gpio_af(GPIOA_BASE, 9, 1);
        gpio_mode(GPIOA_BASE, 10, 2); gpio_af(GPIOA_BASE, 10, 1);
        USART_BRR = 69;                 /* 8 MHz / 115200 */
        USART_CR1 = USART_UE | USART_TE | USART_RE;
        g_uart_on = 1;
    } else {
        if (g_uart_on) { while (!(USART_ISR & USART_TC)) { } }
        USART_CR1 = 0;
        RCC_APB2ENR &= ~RCC_USART1EN;
        gpio_mode(GPIOA_BASE, 9, 3);    /* analog */
        gpio_mode(GPIOA_BASE, 10, 0);   /* bemenet */
        g_uart_on = 0;
    }
    /* PA10 pull-down (AF modban is marad -> az adapter levetelet is latjuk) */
    GPIO_PUPDR(GPIOA_BASE) = (GPIO_PUPDR(GPIOA_BASE) & ~(3u << (10 * 2))) | (2u << (10 * 2));
}
int uart_rx_line_high(void) { return gpio_get(GPIOA_BASE, 10); }
