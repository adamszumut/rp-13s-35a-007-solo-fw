/* console.h — UART-konzol (115200 8N1, TX=PA9, RX=PA10).
 * Csak akkor el, ha USB-UART adapter van rakotve (PA10 pull-down, az adapter TX-e
 * HIGH-ra huzza). A vegleges panelon nincs adapter -> a UART KI, a labak nem hajtanak.
 * Parancsok: h sugo, s statusz, p parameterek, l naplo kiolvasas (barmely billentyu
 * megszakitja), c 1 s-os statusz-sor ki/be, B balansz-szamlalok, W/w hosszu balanszolas, q hiba-nyugtazas.
 * Parameter-iras es naplo-torles NINCS. */
#ifndef CONSOLE_H
#define CONSOLE_H
#define FW_VERSION "1.0.0-rc1"

void con_tick_1s(void);   /* adapter-erzekeles (be/ki) */
void con_poll(void);      /* bejovo parancs kezelese (nem-blokkolo) */
int  con_stream(void);    /* 1 = a 1 s-os statusz-sor kell */
void con_status_line(void);
int  con_ack_take(void);  /* 1 = hiba-nyugtazas kerve (q), egyszer olvashato */
void con_sleep_text(const char *t);   /* az alvas allapota a p kiirashoz */
#include <stdint.h>
/* ertek-esemeny (IMB=, RBL+, RBL-, TOP=, CAP=, SAG=, DRF=) azonnali kiirasa + cellafeszultsegek,
 * alvas kozben is (csak ha az adapter rajta van) */
void con_value_event(const char *tag4, int32_t v);

#endif
