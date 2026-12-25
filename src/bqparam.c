/* bqparam.c — bq76940 vedelmi ertekek a kulso SPI-flash 0. szektoraban. Lasd bqparam.h. */
#include "spiflash.h"
#include "bqparam.h"

#define BQP_MAGIC   0x31505142u   /* "BQP1" */
#define BQP_VERSION 6u   /* v4: chg_max_mv/dsg_min_mv (headroom); v5: OCD/SCD a 13S3P 50E-hez;
                             v6 (user 2026-12-23): chg_max_mv 4200, bq OV 4250 */

typedef struct { uint32_t def, min, max; } rng_t;

/* Defaultok + ervenyes tartomanyok. A tartomanyok a bq76940 lehetosegeit is tukrozik
 * (OV 3,15..4,7 V; UV 1,58..3,1 V a gain/offset-tol fuggoen). */
static const rng_t R_OV   = { 4250,   3600,  4300   };  /* HW (bq) vegso halo, 50 mV a FW toltes-hatar felett */
static const rng_t R_UV   = { 2900,   2000,  3100   };  /* HW (bq) vegso halo */
static const rng_t R_OCD  = { 35000,  1000,  200000 };  /* 3P 50E: ~29 A folyamatos; 35 A / 320 ms */  /* shunt-fuggo kodra kerekitve */
static const rng_t R_SCD  = { 70000,  1000,  400000 };  /* 2 x OCD (Libre Solar mintajara) */
static const rng_t R_CHGOC= { 8000,   0,     100000 };  /* 0 = ki */
static const rng_t R_OVD  = { 1,      1,     8      };
static const rng_t R_UVD  = { 4,      1,     16     };
static const rng_t R_CEND = { 250,    50,    5000   };  /* toltes-vege aram (user 2026-12-24: 500 -> 250; gyari ~1 A) */
static const rng_t R_BEN  = { 1,      0,     1      };
static const rng_t R_BMIN = { 3900,   3500,  4250   };
static const rng_t R_BDEL = { 15,     5,     200    };
static const rng_t R_CUT  = { 3,      0,     20     };
static const rng_t R_BON  = { 10,     2,     120    };  /* balansz BE-szakasz (s) */
static const rng_t R_BOFF = { 5,      1,     120    };  /* balansz KI-szakasz (s) = hutes + meres */
static const rng_t R_CMAX = { 4200,   3600,  4250   };  /* FW toltes-hatar (user 2026-12-23: 4200; a toltes
                                                           vege kis aramu, a tolto KI utan a balanszolo kiegyenlit) */
static const rng_t R_DMIN = { 3150,   2800,  3600   };  /* FW kisutes-hatar (headroom) */

/* a soft hatarok mindig a HW hatarokon BELUL legyenek */
static void soft_fix(bqp_t *p) {
    if (p->chg_max_mv + 30u > p->cell_ov_mv) p->chg_max_mv = p->cell_ov_mv - 30u;
    if (p->dsg_min_mv < p->cell_uv_mv + 100u) p->dsg_min_mv = p->cell_uv_mv + 100u;
}

static bqp_t g_p;
static int      g_sf = 0;          /* van SPI-flash */
static uint32_t g_cap = 0;         /* mentett tanult kapacitas (mAh), 0 = nincs */
static uint32_t g_cap_slot = 0;    /* a kovetkezo ures rés indexe */

static uint32_t crc32(const void *data, uint32_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= p[i];
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
    }
    return ~crc;
}

static uint32_t fix(uint32_t v, const rng_t *r) { return (v < r->min || v > r->max) ? r->def : v; }
static int inr(uint32_t v, const rng_t *r) { return v >= r->min && v <= r->max; }

static void defaults(bqp_t *p) {
    p->magic = BQP_MAGIC; p->version = BQP_VERSION; p->size = (uint16_t)sizeof(bqp_t);
    p->cell_ov_mv = R_OV.def;  p->cell_uv_mv = R_UV.def;
    p->ocd_ma = R_OCD.def;     p->scd_ma = R_SCD.def;
    p->chg_oc_ma = R_CHGOC.def;
    p->ov_delay_s = R_OVD.def; p->uv_delay_s = R_UVD.def;
    p->chg_end_ma = R_CEND.def; p->bal_enable = R_BEN.def;
    p->bal_min_mv = R_BMIN.def; p->bal_delta_mv = R_BDEL.def;
    p->dsg_cut_soc = R_CUT.def;
    p->bal_on_s = R_BON.def; p->bal_off_s = R_BOFF.def;
    p->chg_max_mv = R_CMAX.def; p->dsg_min_mv = R_DMIN.def;
    p->crc = crc32(p, sizeof(bqp_t) - 4u);
}

static int write_flash(bqp_t *p) {
    p->magic = BQP_MAGIC; p->version = BQP_VERSION; p->size = (uint16_t)sizeof(bqp_t);
    p->crc = crc32(p, sizeof(bqp_t) - 4u);
    if (sf_erase_sector(BQP_ADDR) != 0) return -1;
    if (sf_write(BQP_ADDR, (const uint8_t *)p, sizeof(bqp_t)) != 0) return -1;
    bqp_t rb;                                      /* visszaolvasas-ellenorzes */
    sf_read(BQP_ADDR, (uint8_t *)&rb, sizeof(bqp_t));
    const uint8_t *a = (const uint8_t *)p, *b = (const uint8_t *)&rb;
    for (uint32_t i = 0; i < sizeof(bqp_t); i++) if (a[i] != b[i]) return -1;
    return 0;
}

/* kapacitas-rések beolvasasa: az utolso ervenyes ertek + az elso ures rés */
static void cap_scan(void) {
    g_cap = 0; g_cap_slot = BQP_CAP_SLOTS;
    for (uint32_t i = 0; i < BQP_CAP_SLOTS; i++) {
        uint8_t b[8];
        sf_read(BQP_CAP_ADDR + 8u * i, b, 8);
        uint32_t v = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
        uint32_t n = (uint32_t)b[4] | ((uint32_t)b[5] << 8) | ((uint32_t)b[6] << 16) | ((uint32_t)b[7] << 24);
        if (v == 0xFFFFFFFFu && n == 0xFFFFFFFFu) { g_cap_slot = i; break; }   /* elso ures */
        if (n == ~v && v > 0u && v < 1000000u) g_cap = v;                       /* ervenyes */
    }
}

static void lb_after_erase(void);
static int cap_write_slot(uint32_t slot, uint32_t v) {
    uint32_t n = ~v;
    uint8_t b[8] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24),
                     (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24) };
    if (sf_write(BQP_CAP_ADDR + 8u * slot, b, 8) != 0) return -1;
    uint8_t r[8];
    sf_read(BQP_CAP_ADDR + 8u * slot, r, 8);
    for (int i = 0; i < 8; i++) if (r[i] != b[i]) return -1;
    return 0;
}

uint32_t bqp_cap_get(void) { return g_cap; }

/* --- hosszu balanszolas szamlaloja (lasd bqparam.h) --- */
static uint8_t  g_lb_n = 0, g_lb_mode = 0;
static uint32_t g_lb_slot = 0;
static uint32_t build_id(void) {
    uint32_t h = 2166136261u;                      /* FNV-1a; a make egyben fordit -> minden buildnel uj */
    for (const char *p = __DATE__ " " __TIME__; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    return h == 0xFFFFFFFFu ? 0u : h;
}
static void lb_pack(uint8_t *b) {
    uint32_t id = build_id();
    for (int i = 0; i < 4; i++) b[i] = (uint8_t)(id >> (8 * i));
    b[4] = g_lb_n; b[5] = g_lb_mode; b[6] = (uint8_t)~g_lb_n; b[7] = (uint8_t)~g_lb_mode;
}
static void lb_scan(void) {
    uint8_t me[8];
    g_lb_n = 0; g_lb_mode = 0; lb_pack(me);
    g_lb_slot = BQP_LB_SLOTS;
    for (uint32_t i = 0; i < BQP_LB_SLOTS; i++) {
        uint8_t b[8]; int blank = 1, same = 1;
        sf_read(BQP_LB_ADDR + 8u * i, b, 8);
        for (int k = 0; k < 8; k++) if (b[k] != 0xFFu) blank = 0;
        if (blank) { g_lb_slot = i; break; }
        for (int k = 0; k < 4; k++) if (b[k] != me[k]) same = 0;
        if (same && b[6] == (uint8_t)~b[4] && b[7] == (uint8_t)~b[5]) { g_lb_n = b[4]; g_lb_mode = b[5]; }
    }
}
static int lb_write(void) {
    uint8_t b[8], r[8];
    lb_pack(b);
    uint32_t a = BQP_LB_ADDR + 8u * g_lb_slot++;
    if (sf_write(a, b, 8) != 0) return -1;
    sf_read(a, r, 8);
    for (int i = 0; i < 8; i++) if (r[i] != b[i]) return -1;
    return 0;
}
/* a 0. szektor torlese utan: a RAM-beli szamlalo visszairasa */
static void lb_after_erase(void) { g_lb_slot = 0; if (g_lb_n || g_lb_mode) lb_write(); }

void bqp_lb_get(uint8_t *n, uint8_t *mode) { *n = g_lb_n; *mode = g_lb_mode; }
int bqp_lb_set(uint8_t n, uint8_t mode) {
    if (n == g_lb_n && mode == g_lb_mode) return 0;
    g_lb_n = n; g_lb_mode = mode;
    if (!g_sf) return -1;
    if (g_lb_slot >= BQP_LB_SLOTS) {               /* tele: szektor torles, minden vissza */
        bqp_t p = g_p;
        if (write_flash(&p) != 0) return -1;
        g_cap_slot = 0;
        if (g_cap) { uint32_t c = g_cap; g_cap = 0; bqp_cap_save(c); }
        g_lb_slot = 0;
    }
    return lb_write();
}

int bqp_cap_save(uint32_t cap_mah) {
    if (!g_sf || cap_mah == 0u || cap_mah >= 1000000u) return -1;
    if (cap_mah == g_cap) return 0;
    if (g_cap_slot >= BQP_CAP_SLOTS) {             /* tele: szektor torles + bq-blokk vissza */
        bqp_t p = g_p;
        if (write_flash(&p) != 0) return -1;       /* torli a teljes 0. szektort */
        g_cap_slot = 0;
        lb_after_erase();
    }
    if (cap_write_slot(g_cap_slot, cap_mah) != 0) { g_cap_slot = BQP_CAP_SLOTS; return -1; }
    g_cap_slot++;
    g_cap = cap_mah;
    return 0;
}

int bqp_load(int sf_ok) {
    defaults(&g_p);
    g_sf = sf_ok;
    if (!sf_ok) return BQP_SRC_DEFAULT;
    cap_scan();
    lb_scan();

    bqp_t f;
    sf_read(BQP_ADDR, (uint8_t *)&f, sizeof(bqp_t));
    if (f.magic == BQP_MAGIC && f.version == BQP_VERSION && f.size == sizeof(bqp_t)
        && f.crc == crc32(&f, sizeof(bqp_t) - 4u)) {
        /* ervenyes: tartomanyon kivuli mezo -> default (a flash-t NEM irjuk felul) */
        g_p.cell_ov_mv = fix(f.cell_ov_mv, &R_OV);
        g_p.cell_uv_mv = fix(f.cell_uv_mv, &R_UV);
        g_p.ocd_ma     = fix(f.ocd_ma, &R_OCD);
        g_p.scd_ma     = fix(f.scd_ma, &R_SCD);
        g_p.chg_oc_ma  = fix(f.chg_oc_ma, &R_CHGOC);
        g_p.ov_delay_s = fix(f.ov_delay_s, &R_OVD);
        g_p.uv_delay_s = fix(f.uv_delay_s, &R_UVD);
        g_p.chg_end_ma = fix(f.chg_end_ma, &R_CEND);
        /* a flashben meg a regi alapertek (500) all: beallito parancs nincs, tehat nem kezi ertek.
         * Csak a RAM-ban csereljuk, igy nem kell verziovaltas. */
        if (f.chg_end_ma == 500u) g_p.chg_end_ma = R_CEND.def;
        g_p.bal_enable = fix(f.bal_enable, &R_BEN);
        g_p.bal_min_mv = fix(f.bal_min_mv, &R_BMIN);
        g_p.bal_delta_mv = fix(f.bal_delta_mv, &R_BDEL);
        g_p.dsg_cut_soc = fix(f.dsg_cut_soc, &R_CUT);
        g_p.bal_on_s = fix(f.bal_on_s, &R_BON);
        g_p.bal_off_s = fix(f.bal_off_s, &R_BOFF);
        g_p.chg_max_mv = fix(f.chg_max_mv, &R_CMAX);
        g_p.dsg_min_mv = fix(f.dsg_min_mv, &R_DMIN);
        if (g_p.cell_uv_mv >= g_p.cell_ov_mv) { g_p.cell_ov_mv = R_OV.def; g_p.cell_uv_mv = R_UV.def; }
        soft_fix(&g_p);
        return BQP_SRC_FLASH;
    }
    /* ures / regi tartalom -> default kiirasa (a szektor-torles a kapacitas-reseket is torli:
     * a tanult kapacitast visszairjuk) */
    if (write_flash(&g_p) != 0) return BQP_SRC_DEFAULT;
    g_cap_slot = 0;
    lb_after_erase();
    if (g_cap) { uint32_t c = g_cap; g_cap = 0; bqp_cap_save(c); }
    return BQP_SRC_WRITTEN;
}

const bqp_t *bqp_get(void) { return &g_p; }

int bqp_save(const bqp_t *p) {
    if (!inr(p->cell_ov_mv, &R_OV) || !inr(p->cell_uv_mv, &R_UV) || p->cell_uv_mv >= p->cell_ov_mv
        || !inr(p->ocd_ma, &R_OCD) || !inr(p->scd_ma, &R_SCD) || !inr(p->chg_oc_ma, &R_CHGOC)
        || !inr(p->ov_delay_s, &R_OVD) || !inr(p->uv_delay_s, &R_UVD)
        || !inr(p->chg_end_ma, &R_CEND) || !inr(p->bal_enable, &R_BEN) || !inr(p->bal_min_mv, &R_BMIN)
        || !inr(p->bal_delta_mv, &R_BDEL) || !inr(p->dsg_cut_soc, &R_CUT)
        || !inr(p->bal_on_s, &R_BON) || !inr(p->bal_off_s, &R_BOFF)
        || !inr(p->chg_max_mv, &R_CMAX) || !inr(p->dsg_min_mv, &R_DMIN)
        || p->chg_max_mv + 30u > p->cell_ov_mv || p->dsg_min_mv < p->cell_uv_mv + 100u) return -1;
    bqp_t n = *p;
    if (write_flash(&n) != 0) return -1;
    g_p = n;
    g_cap_slot = 0;                                /* a torles a kapacitas-reseket is vitte */
    lb_after_erase();
    if (g_cap) { uint32_t c = g_cap; g_cap = 0; bqp_cap_save(c); }
    return 0;
}
