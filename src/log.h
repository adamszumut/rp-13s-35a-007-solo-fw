/* log.h — korpuffer naplo a W25Q16-ra, ESP-idobelyeggel (§C2).
 * Keret (gyari-inspiralt): AA 55 | ts[4 LE] | len(1) | payload[len] | csum(1).
 *   csum = (AA..payload bajtok osszege) & 0xFF.  Rekord-hossz = len + 8.
 * A naplo az 1. szektortol indul: a 0. szektor a bq-parameter blokk (bqparam.h).
 * Szervezes: szektoronkent (4 KB) fejlec [magic(2)+seq(4 LE)]; a rekordok a
 * fejlec utan toltenek; teli szektornal a kovetkezo (legregebbi) szektor torlodik
 * es seq++ -> egyszeru, korbeforgo naplo. Boot: a legnagyobb seq-u szektor a fej. */
#ifndef LOG_H
#define LOG_H
#include <stdint.h>

int      log_init(void);                               /* 0=OK (flash+fej), -1=nincs flash */
int      log_append(const uint8_t *payload, uint8_t len); /* len<=64; 0=OK */
uint32_t log_head(void);                               /* abszolut iro-offset */
uint32_t log_seq(void);                                /* aktualis szektor seq */
void     log_read(uint32_t addr, uint8_t *buf, uint32_t len); /* nyers flash-olvasas (CAN-dump) */

/* Csak-olvaso bejaras (legregebbi -> legujabb). cb: (ctx, szektor-seq, ts, payload, len,
 * csum_ok) -> 0 = tovabb, !=0 = stop. TORLES-fuggveny szandekosan NINCS. */
typedef int (*log_cb_t)(void *ctx, uint32_t seq, uint32_t ts, const uint8_t *p, uint8_t len, int csum_ok);
uint32_t log_iter(log_cb_t cb, void *ctx);

#endif
