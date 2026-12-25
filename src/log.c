/* log.c — korpuffer naplo a W25Q16-on. Lasd log.h a keret/szervezes leirasert. */
#include "spiflash.h"
#include "log.h"
#include "sys.h"   /* time_now_unix, uptime_s */
#include "wdg.h"

#define HDR      6u          /* szektor-fejlec: magic(2) + seq(4 LE) */
#define MAGIC0   0xA5u
#define MAGIC1   0x5Au
#define NSECT    (SF_SIZE / SF_SECTOR)
#define LOG_FIRST_SECT 1u    /* 0. szektor = bq-parameter blokk (bqparam.h) */
#define MAX_PL   64u

static uint32_t g_cur = 0, g_wr = 0, g_seq = 0;
static int g_ok = 0;

static void wr_hdr(uint32_t sect, uint32_t seq) {
    uint8_t h[HDR] = { MAGIC0, MAGIC1,
                       (uint8_t)seq, (uint8_t)(seq >> 8), (uint8_t)(seq >> 16), (uint8_t)(seq >> 24) };
    sf_write(sect * SF_SECTOR, h, HDR);
}
static int rd_hdr(uint32_t sect, uint32_t *seq) {
    uint8_t h[HDR];
    sf_read(sect * SF_SECTOR, h, HDR);
    if (h[0] != MAGIC0 || h[1] != MAGIC1) return 0;
    *seq = (uint32_t)h[2] | ((uint32_t)h[3] << 8) | ((uint32_t)h[4] << 16) | ((uint32_t)h[5] << 24);
    return 1;
}

int log_init(void) {
    if (sf_init() != 0) return -1;

    uint32_t best = 0, bestseq = 0; int found = 0;
    for (uint32_t s = LOG_FIRST_SECT; s < NSECT; s++) {
        uint32_t seq;
        if (rd_hdr(s, &seq)) { if (!found || seq > bestseq) { found = 1; best = s; bestseq = seq; } }
    }

    if (!found) {                 /* ures flash -> formazas */
        sf_erase_sector(LOG_FIRST_SECT * SF_SECTOR);
        wr_hdr(LOG_FIRST_SECT, 1);
        g_cur = LOG_FIRST_SECT; g_seq = 1; g_wr = LOG_FIRST_SECT * SF_SECTOR + HDR; g_ok = 1;
        return 0;
    }

    g_cur = best; g_seq = bestseq;
    /* fej keresese a szektorban: rekordokon vegiglepes AA55-ig */
    uint32_t off = HDR;
    while (off + 8u <= SF_SECTOR) {
        uint8_t hd[8];
        sf_read(best * SF_SECTOR + off, hd, 8);
        if (hd[0] != 0xAA || hd[1] != 0x55) break;    /* ures (0xFF) / vege */
        uint32_t total = 8u + hd[6];                  /* hd[6] = payload len */
        if (off + total > SF_SECTOR) break;
        off += total;
    }
    g_wr = best * SF_SECTOR + off;
    g_ok = 1;
    return 0;
}

int log_append(const uint8_t *payload, uint8_t len) {
    if (!g_ok || len > MAX_PL) return -1;
    uint32_t total = (uint32_t)len + 8u;
    uint32_t sect_base = g_cur * SF_SECTOR;

    if (g_wr + total > sect_base + SF_SECTOR) {       /* nem fer -> uj szektor (korbe) */
        uint32_t next = g_cur + 1u;
        if (next >= NSECT) next = LOG_FIRST_SECT;     /* a 0. (bq-param) szektort kihagyja */
        sf_erase_sector(next * SF_SECTOR);
        g_seq++;
        wr_hdr(next, g_seq);
        g_cur = next; sect_base = next * SF_SECTOR; g_wr = sect_base + HDR;
    }

    uint8_t rec[8 + MAX_PL];
    /* nincs ido-szinkron (custom: nincs ESP) -> ebren toltott mp a boot ota */
    uint32_t ts = time_valid() ? time_now_unix() : uptime_s();   /* boot ota, alvassal egyutt */
    rec[0] = 0xAA; rec[1] = 0x55;
    rec[2] = (uint8_t)ts; rec[3] = (uint8_t)(ts >> 8);
    rec[4] = (uint8_t)(ts >> 16); rec[5] = (uint8_t)(ts >> 24);
    rec[6] = len;
    for (uint8_t i = 0; i < len; i++) rec[7 + i] = payload[i];
    uint8_t cs = 0;
    for (uint32_t i = 0; i < 7u + len; i++) cs = (uint8_t)(cs + rec[i]);
    rec[7 + len] = cs;

    sf_write(g_wr, rec, total);
    g_wr += total;
    return 0;
}

uint32_t log_head(void) { return g_wr; }
uint32_t log_seq(void)  { return g_seq; }

void log_read(uint32_t addr, uint8_t *buf, uint32_t len) {
    for (uint32_t i = 0; i < len; i++) buf[i] = (addr + i < SF_SIZE) ? 0 : 0xFF;
    uint32_t n = (addr < SF_SIZE) ? ((addr + len <= SF_SIZE) ? len : (SF_SIZE - addr)) : 0;
    if (n) sf_read(addr, buf, n);
}

/* Csak-olvaso bejaras a legregebbi rekordtol a legujabbig (UART-kiolvasashoz).
 * A korpuffer sorrendje: a fej-szektor UTANI szektor a legregebbi (ha van fejlece).
 * cb != 0 visszateres -> megszakitas. Visszaad: a bejart rekordok szama. */
uint32_t log_iter(log_cb_t cb, void *ctx) {
    if (!g_ok) return 0;
    uint32_t cnt = 0;
    uint32_t s = g_cur;
    for (uint32_t k = 0; k < NSECT - LOG_FIRST_SECT; k++) {
        s = s + 1u; if (s >= NSECT) s = LOG_FIRST_SECT;   /* g_cur+1 ... g_cur */
        wdg_kick();                                        /* hosszu kiolvasas: ne resetelj */
        uint32_t seq;
        if (!rd_hdr(s, &seq)) continue;
        uint32_t off = HDR;
        while (off + 8u <= SF_SECTOR) {
            uint8_t rec[8 + MAX_PL];
            uint32_t a = s * SF_SECTOR + off;
            sf_read(a, rec, 7);
            if (rec[0] != 0xAA || rec[1] != 0x55) break;
            uint8_t len = rec[6];
            if (len > MAX_PL || off + 8u + len > SF_SECTOR) break;
            sf_read(a + 7, rec + 7, (uint32_t)len + 1u);
            uint8_t cs = 0;
            for (uint32_t i = 0; i < 7u + len; i++) cs = (uint8_t)(cs + rec[i]);
            uint32_t ts = (uint32_t)rec[2] | ((uint32_t)rec[3] << 8) | ((uint32_t)rec[4] << 16) | ((uint32_t)rec[5] << 24);
            cnt++;
            if (cb(ctx, seq, ts, rec + 7, len, cs == rec[7 + len])) return cnt;
            off += 8u + len;
        }
    }
    return cnt;
}
