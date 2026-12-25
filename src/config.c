/* config.c — parameter-tar + belso-flash ping-pong perzisztencia (bms_custom). */
#include "regs.h"
#include "flash.h"
#include "config.h"

/* Config-lapok (lasd stm32f072cb.ld / linker symbol) */
#define CFG_PAGE_A 0x0801F000u
#define CFG_PAGE_B 0x0801F800u
#define CFG_MAGIC  0x314F4C53u   /* "SOL1" — ELTER a bms_fw "BMS1"-tol! */
#define CFG_VERSION 6u   /* v3: esemeny-alapu naplo, disp_to_s; v4: mod_detect; v5: cc/rbal/egeszseg;
                            v6: log_hi_ma 15 A, cap_mah 15000 */

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t seq;              /* ping-pong sorszam (a nagyobb az ervenyes) */
    uint32_t val[P_COUNT];
    uint32_t crc;              /* az elozo bajtokra (ezt a mezot kihagyva) */
} cfg_t;

typedef struct { const char *name; uint32_t def, min, max; } param_desc_t;

static const param_desc_t PARAMS[P_COUNT] = {
    [P_PACK_UV_MV]      = { "pack_uv_mv",  39000, 20000, 60000  },
    [P_PACK_OV_MV]      = { "pack_ov_mv",  54800, 40000, 60000  },
    [P_RSENSE_UOHM]     = { "rsense_uohm", 1522,  100,   20000  }, /* kalibralva 2026-12-21: BMS -2032 mA vs DL24P 2,003 A (1500*1,0145) */
    [P_OT_DEGx10]       = { "ot_degx10",   600,   200,   1200   },
    [P_LOG_HIGH_I_MA]   = { "log_hi_ma",   15000, 1000,  200000 }, /* user 2026-12-22: 30 -> 15 A */
    [P_SLEEP_CURRENT_MA]= { "sleep_i_ma",  150,   10,    20000  },
    [P_AWAKE_TIMEOUT_S] = { "awake_to_s",  30,    1,     3600   },
    [P_SLEEP_LOG_S]     = { "sleep_log_s", 0,     0,     86400  }, /* 0 = nincs periodikus wake */
    [P_NTC_BETA]        = { "ntc_beta",    3435,  1000,  6000   },
    [P_NTC_R25_OHM]     = { "ntc_r25",     10000, 1000,  200000 },
    [P_NTC_PULLUP_OHM]  = { "ntc_pullup",  10000, 1000,  200000 },
    [P_NTC_VBIAS_MV]    = { "ntc_vbias",   3300,  1000,  3600   },
    [P_FET_ENABLE]      = { "fet_enable",  1,     0,     1      },
    [P_DISP_TO_S]       = { "disp_to_s",   10,    2,     600    },
    /* PADON IGAZOLVA (2026-12-22, 'g'): modul nelkul PD=0 PU=1 (lebeg), bent PD=1 PU=1,
     * erintve PD=0 PU=0 -> a touch-IC hajtja a PB14-et, a felismeres megbizhato. */
    [P_MOD_DETECT]      = { "mod_detect",  1,     0,     1      },
    /* v5 (2026-12-22): coulomb-szamlalas, nyugalmi balanszolas, cella-egeszseg */
    [P_CAP_MAH]         = { "cap_mah",     15000, 1000,  60000  }, /* 3P x Samsung 50E (5000 mAh) = 15 Ah névleges; a FW tanulja */
    [P_REST_S]          = { "rest_s",      1800,  60,    86400  },
    [P_RBAL_EN]         = { "rbal_en",     1,     0,     1      },
    [P_RBAL_DELTA_MV]   = { "rbal_dmv",    30,    10,    300    },
    [P_RBAL_MIN_MV]     = { "rbal_min_mv", 3800,  3000,  4200   }, /* user 2026-12-22: 3800 (lapos OCV-szakasz alatt ne) */
    [P_IMB_WARN_MV]     = { "imb_warn_mv", 100,   20,    1000   },
    [P_DRIFT_MV]        = { "drift_mv",    15,    5,     200    },
    [P_SAG_WARN_MV]     = { "sag_warn_mv", 60,    10,    500    },
};

static cfg_t g_cfg;
static uint32_t g_active_page = CFG_PAGE_A; /* ahol a legfrissebb van */
static int g_defaults = 0;

/* CRC32 (reflektalt, poly 0xEDB88320) — szoftveres, perifeeria nelkul */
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

static int cfg_valid(const cfg_t *c) {
    if (c->magic != CFG_MAGIC || c->version != CFG_VERSION) return 0;
    uint32_t want = crc32(c, sizeof(cfg_t) - sizeof(uint32_t));
    return want == c->crc;
}

static void load_defaults(void) {
    g_cfg.magic = CFG_MAGIC;
    g_cfg.version = CFG_VERSION;
    g_cfg.seq = 0;
    for (int i = 0; i < P_COUNT; i++) g_cfg.val[i] = PARAMS[i].def;
    g_cfg.crc = crc32(&g_cfg, sizeof(cfg_t) - sizeof(uint32_t));
    g_defaults = 1;
}

void cfg_load(void) {
    const cfg_t *a = (const cfg_t *)CFG_PAGE_A;
    const cfg_t *b = (const cfg_t *)CFG_PAGE_B;
    int va = cfg_valid(a), vb = cfg_valid(b);

    if (va && vb) {
        if ((int16_t)(a->seq - b->seq) >= 0) { g_cfg = *a; g_active_page = CFG_PAGE_A; }
        else                                 { g_cfg = *b; g_active_page = CFG_PAGE_B; }
        g_defaults = 0;
    } else if (va) { g_cfg = *a; g_active_page = CFG_PAGE_A; g_defaults = 0; }
    else if (vb)  { g_cfg = *b; g_active_page = CFG_PAGE_B; g_defaults = 0; }
    else           { load_defaults(); g_active_page = CFG_PAGE_A; }
}

int cfg_from_defaults(void) { return g_defaults; }

uint32_t cfg_get(int id) { return (id >= 0 && id < P_COUNT) ? g_cfg.val[id] : 0; }

int cfg_set(int id, uint32_t val) {
    if (id < 0 || id >= P_COUNT) return -1;
    if (val < PARAMS[id].min || val > PARAMS[id].max) return -1;
    g_cfg.val[id] = val;
    return 0;
}

int cfg_commit(void) {
    uint32_t target = (g_active_page == CFG_PAGE_A) ? CFG_PAGE_B : CFG_PAGE_A;
    g_cfg.magic = CFG_MAGIC;
    g_cfg.version = CFG_VERSION;
    g_cfg.seq++;
    g_cfg.crc = crc32(&g_cfg, sizeof(cfg_t) - sizeof(uint32_t));
    if (flash_erase_page(target) != 0) return -1;
    if (flash_program(target, &g_cfg, sizeof(cfg_t)) != 0) return -1;
    if (!cfg_valid((const cfg_t *)target)) return -1;
    g_active_page = target;
    g_defaults = 0;
    return 0;
}

const char *cfg_name(int id) { return (id >= 0 && id < P_COUNT) ? PARAMS[id].name : "?"; }
uint32_t cfg_min(int id) { return (id >= 0 && id < P_COUNT) ? PARAMS[id].min : 0; }
uint32_t cfg_max(int id) { return (id >= 0 && id < P_COUNT) ? PARAMS[id].max : 0; }
