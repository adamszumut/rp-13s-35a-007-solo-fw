/* sys.h — ora/SysTick + debug-UART (PA9 TX) + LED-ek.
 * Ora: HSI 8 MHz (reset default), nincs PLL. */
#ifndef SYS_H
#define SYS_H
#include <stdint.h>

void     sys_init(void);          /* GPIO/USART/SysTick/LED init */
uint32_t millis(void);            /* ota eltelt ms (SysTick) */
void     delay_ms(uint32_t ms);
/* Uzemido a boot ota, az alvassal (STOP) egyutt: a SysTick STOP-ban all, ezert az
 * alvasban eltoltott idot a main az RTC-ebresztesekbol adja hozza (sys_add_sleep_s). */
uint32_t uptime_s(void);
void     sys_add_sleep_s(uint32_t s);
uint32_t sys_slept_s(void);       /* ebbol alvasban toltott mp a boot ota */

/* allapot-LED-ek: PF1=zold, PB0=kek, PB8=piros */
void led_green_toggle(void);
void led_set(int green, int blue, int red);   /* aktiv-alacsony, rail-gate-elt */
void led_release(void);                       /* labak analog modba (rail-KI elott) */

/* debug-UART (fejlesztoi; a veglegesben PA9 nem lesz kivezetve) */
void uart_putc(char c);
void uart_puts(const char *s);
void uart_flush(void);            /* varakozas a kuldes vegere (STOP elott) */
void uart_u32(uint32_t v);        /* tizedes */
void uart_hex32(uint32_t v);      /* 0x8 jegy */
void uart_hex8(uint32_t v);       /* 2 jegy, prefix nelkul */

/* UART csak adapterrel: PA10 pull-down; HIGH = rakotott adapter. Adapter nelkul minden
 * uart_* fv no-op. */
void uart_enable(int on);
int  uart_on(void);
int  uart_rx_line_high(void);     /* PA10 szintje (adapter-erzekeles) */

/* debug-UART RX (PA10) — parancskonzol */
int  uart_rx_ready(void);         /* 1 ha van bejovo bajt */
int  uart_getc_nb(void);          /* bejovo bajt vagy -1 (nem-blokkolo) */

/* ESP-rol kapott pontos ido (nincs LSE kristaly; §C1). A ket szinkron kozott a
 * SysTick-bol szamoljuk. Naplo-idobelyeghez. */
void     time_set_unix(uint32_t unix);
uint32_t time_now_unix(void);         /* 0 ha meg nem volt szinkron */
int      time_valid(void);

#endif
