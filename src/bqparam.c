/* bqparam.c — bq76940 vedelmi ertekek a kulso SPI-flash 0. szektoraban. Lasd bqparam.h. */
#include "spiflash.h"
#include "bqparam.h"

#define BQP_MAGIC   0x31505142u   /* "BQP1" */
#define BQP_VERSION 5u   /* v4: chg_max_mv/dsg_min_mv (headroom); v5: OCD/SCD a 13S3P 50E-hez */

typedef struct { uint32_t def, min, max; } rng_t;

/* Defaultok + ervenyes tartomanyok. A tartomanyok a bq76940 lehetosegeit is tukrozik
 * (OV 3,15..4,7 V; UV 1,58..3,1 V a gain/offset-tol fuggoen). */
static const rng_t R_OV   = { 4200,   3600,  4300   };  /* HW (bq) vegso halo: Li-ion max */
static const rng_t R_UV   = { 2900,   2000,  3100   };  /* HW (bq) vegso halo */
static const rng_t R_OCD  = { 35000,  1000,  200000 };  /* 3P 50E: ~29 A folyamatos; 35 A / 320 ms */  /* shunt-fuggo kodra kerekitve */
static const rng_t R_SCD  = { 70000,  1000,  400000 };  /* 2 x OCD (Libre Solar mintajara) */
static const rng_t R_CHGOC= { 8000,   0,     100000 };  /* 0 = ki */
static const rng_t R_OVD  = { 1,      1,     8      };
static const rng_t R_UVD  = { 4,      1,     16     };
static const rng_t R_CEND = { 500,    50,    5000   };  /* toltes-vege aram (gyari ~1 A) */
static const rng_t R_BEN  = { 1,      0,     1      };
static const rng_t R_BMIN = { 3900,   3500,  4250   };
static const rng_t R_BDEL = { 15,     5,     200    };
static const rng_t R_CUT  = { 3,      0,     20     };
static const rng_t R_BON  = { 10,     2,     120    };  /* balansz BE-szakasz (s) */
static const rng_t R_BOFF = { 5,      1,     120    };  /* balansz KI-szakasz (s) = hutes + meres */
static const rng_t R_CMAX = { 4150,   3600,  4250   };  /* FW toltes-hatar (headroom) */
static const rng_t R_DMIN = { 3150,   2800,  3600   };  /* FW kisutes-hatar (headroom) */

/* a soft hatarok mindig a HW hatarokon BELUL legyenek */
static void soft_fix(bqp_t *p) {
    if (p->chg_max_mv + 30u > p->cell_ov_mv) p->chg_max_mv = p->cell_ov_mv - 30u;
    if (p->dsg_min_mv < p->cell_uv_mv + 100u) p->dsg_min_mv = p->cell_uv_mv + 100u;
}

static bqp_t g_p;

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

int bqp_load(int sf_ok) {
    defaults(&g_p);
    if (!sf_ok) return BQP_SRC_DEFAULT;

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
    /* ures / regi tartalom -> default kiirasa */
    return (write_flash(&g_p) == 0) ? BQP_SRC_WRITTEN : BQP_SRC_DEFAULT;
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
    return 0;
}
