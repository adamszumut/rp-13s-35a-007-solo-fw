/* chg.c — toltes/merites allapotgep + balanszolas + alacsony-SOC lekapcsolas. Lasd chg.h. */
#include "chg.h"
#include "bq.h"
#include "bqparam.h"
#include "config.h"
#include "health.h"
#include "soc.h"
#include "sys.h"

#define CHG_DETECT_MA     150u      /* toltes-kezdet: toltoaram e folott ... */
#define CHG_DETECT_S      3u        /* ... ennyi mp-ig */
#define CHG_END_S         30u       /* chg_end_ma alatt ennyi mp -> toltes vege */
#define TOPBAL_MAX_S      7200u     /* toltes vegi balanszolas max. ideje */
/* "tele"/ujratoltes a FW TOLTES-HATARHOZ (chg_max_mv, headroom a bq OV alatt) kepest */
#define FULL_NEAR_MV      150u      /* "tele": legnagyobb cella >= chg_max - ez */
#define FULL_RESTART_MV   250u      /* FULL feloldas: legnagyobb cella < chg_max - ez */
#define CMAX_HYST_MV      100u      /* chg_max eleres utan a CHG addig tiltva, mig ennyivel ala nem esik */
#define DSG_START_S       2u
#define DSG_END_S         5u
#define LOWCUT_S          5u
/* nyugalom / nyugalmi balanszolas / beeses-meres */
#define RP_REPEAT_S       (12u * 3600u) /* folyamatos nyugalomban ennyi idonkent uj nyugalmi pont */
#define RB_ON_S           50u       /* nyugalmi balansz BE-szakasz */
#define RB_OFF_S          10u       /* ... KI-szakasz (ekkor mer es valaszt) */
#define RB_MAX_S          (8u * 3600u)  /* egy nyugalmi szakaszban legfeljebb ennyi balansz */
#define SAG_AT_S          3u        /* merites kezdete utan ennyi mp-cel mer beesest */
#define REST_REF_MAX_AGE  30u       /* a nyugalmi cella-referencia ennyi mp-ig ervenyes */
static int      s_state = CS_IDLE;
static uint32_t s_chg_cnt = 0, s_end_cnt = 0, s_topbal_s = 0;
static int      s_dsg = 0;
static uint32_t s_dsg_on_cnt = 0, s_dsg_off_cnt = 0, s_low_cnt = 0;
static int      s_lowcut = 0;
static uint16_t s_bal = 0;
static uint32_t s_bal_t = 0;       /* mp az aktualis balansz-szakaszban */
static int      s_bal_phase_on = 0;/* 1 = BE-szakasz (bitek kiirva) */
static int      s_bal_active = 0;  /* 1 = a balansz-ciklus dolgozik (LED-jelzeshez) */
static int      s_cmax = 0;        /* 1 = elerte a chg_max-ot -> CHG tiltva (hiszterezissel) */

/* nyugalom */
static uint32_t s_rest_s = 0, s_next_rp = 0, s_rest_age = 0xFFFFu;
static int      s_rest_mv[13];
static uint16_t s_bal_phys = 0;    /* a legutobbi nyugalmi pont ota balanszolt fizikai cellak */
static uint32_t s_dsg_t = 0;       /* mp a merites kezdete ota */
/* nyugalmi balanszolas */
static int      s_rb = 0, s_rb_on = 0;
static uint32_t s_rb_t = 0, s_rb_total = 0;

static int cells_read(int *mv, int *vmin, int *vmax) {
    int lo = 100000, hi = 0, n = 0;
    for (int i = 0; i < 13; i++) {
        mv[i] = bq_cell_mv(i);
        if (mv[i] <= 0) continue;
        n++;
        if (mv[i] < lo) lo = mv[i];
        if (mv[i] > hi) hi = mv[i];
    }
    *vmin = lo; *vmax = hi;
    return n == 13;
}

/* Moho valasztas: a legmagasabb jogosult cellaval kezdve, fizikailag szomszedos
 * cella sosem kerul be (bq: szomszedos CB tilos; a rovidre zart VC9/VC14 nincs a
 * CELL_MAP-ben, ezert sosem kap bitet). */
static uint16_t bal_pick_th(const int *mv, int vmin, int min_mv, int delta_mv, uint16_t *phys_out) {
    uint16_t sel_phys = 0, mask = 0;
    for (;;) {
        int best = -1;
        for (int i = 0; i < 13; i++) {
            if (sel_phys & (1u << i)) continue;
            if (mv[i] <= min_mv) continue;
            if (mv[i] - vmin <= delta_mv) continue;
            if (i > 0  && (sel_phys & (1u << (i - 1)))) continue;
            if (i < 12 && (sel_phys & (1u << (i + 1)))) continue;
            if (best < 0 || mv[i] > mv[best]) best = i;
        }
        if (best < 0) break;
        sel_phys |= (uint16_t)(1u << best);
        mask |= (uint16_t)(1u << (bq_cell_vc(best) - 1));
    }
    if (phys_out) *phys_out = sel_phys;
    return mask;
}
static uint16_t bal_pick(const int *mv, int vmin) {
    const bqp_t *b = bqp_get();
    uint16_t phys = 0;
    uint16_t m = bal_pick_th(mv, vmin, (int)b->bal_min_mv, (int)b->bal_delta_mv, &phys);
    s_bal_phys |= phys;
    return m;
}

static void bal_set(uint16_t m);

/* ---- nyugalom: OCV-pont, cella-egeszseg, nyugalmi balanszolas ----
 * dt = eltelt mp (ebren 1, alvasban az RTC-ebresztes WDG_SLEEP_WAKE_S-e). */
static void rb_stop(int spread) {
    if (!s_rb) return;
    bal_set(0);
    s_rb = 0; s_rb_on = 0; s_rb_t = 0;
    health_push("RBL-", spread);
}

static void rest_logic(int bq_ok, long i_ma, uint32_t dt, const int *mv, int cells_ok, int vmin, int vmax) {
    long ia = i_ma < 0 ? -i_ma : i_ma;
    int resting = bq_ok && ia < (long)cfg_get(P_SLEEP_CURRENT_MA) && !s_dsg
                  && (s_state == CS_IDLE || s_state == CS_FULL);
    uint32_t rest_wait = cfg_get(P_REST_S);
    if (!resting) {
        if (s_rest_s) { rb_stop(cells_ok ? vmax - vmin : 0); }
        s_rest_s = 0; s_rb_total = 0; s_next_rp = rest_wait;
        if (s_rest_age < 0xFFFFu) s_rest_age += dt;
        return;
    }
    s_rest_s += dt;
    if (s_next_rp == 0) s_next_rp = rest_wait;

    /* nyugalmi referencia (a merites-eleji beeses-meresehez); balansz BE-szakaszban nem,
     * mert a balanszolt cella feszultsege kicsit lejjebb latszik */
    if (cells_ok && !s_rb_on) {
        for (int i = 0; i < 13; i++) s_rest_mv[i] = mv[i];
        s_rest_age = 0;
    }
    if (!cells_ok || s_rest_s < rest_wait) return;

    /* nyugalmi pont: rest_wait utan, aztan RP_REPEAT_S-enkent (nem balansz BE-szakaszban) */
    if (!s_rb_on && s_rest_s >= s_next_rp) {
        health_rest_point(mv, soc_percent(bq_pack_mv()), uptime_s(), s_bal_phys);
        s_bal_phys = 0;
        s_next_rp = s_rest_s + RP_REPEAT_S;
    }

    /* nyugalmi balanszolas: szakaszos (RB_ON_S BE / RB_OFF_S KI), a KI-szakasz vegen dont */
    const bqp_t *b = bqp_get();
    if (!cfg_get(P_RBAL_EN) || !b->bal_enable) { rb_stop(vmax - vmin); return; }
    int dmv = (int)cfg_get(P_RBAL_DELTA_MV), minmv = (int)cfg_get(P_RBAL_MIN_MV);
    int spread = vmax - vmin;
    s_rb_t += dt;
    if (s_rb && s_rb_on) {
        s_rb_total += dt;
        if (s_rb_t >= RB_ON_S) { bal_set(0); s_rb_on = 0; s_rb_t = 0; }
        return;
    }
    if (s_rb && s_rb_t < RB_OFF_S) return;           /* KI-szakasz: a cellak megnyugszanak */
    if (!s_rb) {
        if (spread <= dmv || vmax <= minmv || s_rb_total >= RB_MAX_S) return;
        s_rb = 1;
        health_push("RBL+", spread);
    } else if (spread <= dmv / 2 || vmax <= minmv || s_rb_total >= RB_MAX_S) {
        rb_stop(spread);
        return;
    }
    uint16_t phys = 0;
    uint16_t m = bal_pick_th(mv, vmin, minmv, dmv / 2, &phys);
    if (!m) { rb_stop(spread); return; }
    bal_set(m);
    s_bal_phys |= phys;
    s_rb_on = 1; s_rb_t = 0;
}

/* alvasbol (RTC-ebresztes): nyugalmi logika dt mp-cel */
void chg_rest_tick(int bq_ok, long i_ma, uint32_t dt) {
    int mv[13], vmin = 0, vmax = 0;
    int ok = bq_ok ? cells_read(mv, &vmin, &vmax) : 0;
    rest_logic(bq_ok, i_ma, dt, mv, ok, vmin, vmax);
}
uint32_t chg_rest_s(void)        { return s_rest_s; }
int      chg_rest_balancing(void) { return s_rb; }

static void bal_set(uint16_t m) {
    if (m != s_bal) { bq_set_balance(m); s_bal = m; }
}

void chg_bal_off(void) {
    bq_set_balance(0); s_bal = 0;
    s_bal_t = 0; s_bal_phase_on = 0; s_bal_active = 0;
    s_rb = 0; s_rb_on = 0; s_rb_t = 0;
}

/* toltes vege -> "tele" vagy nyugalom; a vegso elteres a cella-egeszseghez */
static void charge_finished(int cells_ok, int vmin, int vmax, uint32_t cmax, long pack_mv) {
    int full = cells_ok && (uint32_t)vmax + FULL_NEAR_MV >= cmax;
    s_state = full ? CS_FULL : CS_IDLE;
    if (cells_ok) health_top(vmax - vmin);
    if (full) soc_cc_full(pack_mv);
}

uint32_t chg_tick(int bq_ok, long i_ma, int soc) {
    uint32_t ev = 0;
    if (!bq_ok) return 0;
    const bqp_t *b = bqp_get();
    long ichg = (long)BQ_CHG_SIGN * i_ma;          /* + = toltes */
    long idsg = -ichg;
    int mv[13], vmin, vmax;
    int cells_ok = cells_read(mv, &vmin, &vmax);

    /* ---- merites ---- */
    uint32_t dsg_thr = cfg_get(P_SLEEP_CURRENT_MA);
    if (!s_dsg) {
        s_dsg_on_cnt = (idsg > (long)dsg_thr) ? s_dsg_on_cnt + 1 : 0;
        if (s_dsg_on_cnt >= DSG_START_S) { s_dsg = 1; s_dsg_off_cnt = 0; s_dsg_t = 0; ev |= CHG_EV_DSG_START; }
    } else {
        s_dsg_off_cnt = (idsg <= (long)dsg_thr) ? s_dsg_off_cnt + 1 : 0;
        if (s_dsg_off_cnt >= DSG_END_S) { s_dsg = 0; s_dsg_on_cnt = 0; ev |= CHG_EV_DSG_END; }
        /* merites eleji beeses cellankent (nagy belso ellenallasu cella keresese) */
        if (++s_dsg_t == SAG_AT_S && cells_ok &&
            s_rest_age <= REST_REF_MAX_AGE + SAG_AT_S + DSG_START_S)
            health_sag(s_rest_mv, mv, idsg);
    }

    /* FW toltes-hatar (headroom): barmely cella >= chg_max -> CHG tiltva, hiszterezissel */
    uint32_t cmax = b->chg_max_mv;
    if (cells_ok) {
        if ((uint32_t)vmax >= cmax) s_cmax = 1;
        else if ((uint32_t)vmax + CMAX_HYST_MV <= cmax) s_cmax = 0;
    }

    /* ---- alacsony SOC lekapcsolas (csak merites kozben) ---- */
    if (s_dsg && !s_lowcut && soc >= 0 && soc <= (int)b->dsg_cut_soc) {
        if (++s_low_cnt >= LOWCUT_S) { s_lowcut = 1; ev |= CHG_EV_LOWCUT; }
    } else {
        s_low_cnt = 0;
    }

    /* ---- toltes allapotgep ---- */
    long pk = bq_pack_mv();
    switch (s_state) {
        case CS_IDLE:
        case CS_FULL:
            if (s_state == CS_FULL && cells_ok && (uint32_t)vmax + FULL_RESTART_MV < cmax)
                s_state = CS_IDLE;                    /* eleg lemerult -> ujra tolthető */
            if (s_state == CS_IDLE) {
                s_chg_cnt = (ichg > (long)CHG_DETECT_MA) ? s_chg_cnt + 1 : 0;
                if (s_chg_cnt >= CHG_DETECT_S) {
                    s_state = CS_CHARGING; s_end_cnt = 0; s_lowcut = 0;
                    health_charge_start();
                    ev |= CHG_EV_CHG_START;
                }
            }
            break;
        case CS_CHARGING:
            s_end_cnt = (ichg < (long)b->chg_end_ma) ? s_end_cnt + 1 : 0;
            if (s_end_cnt >= CHG_END_S || s_cmax) {   /* aram-alapu vege VAGY elerte a chg_max-ot */
                ev |= CHG_EV_CHG_END;
                s_chg_cnt = 0;
                int unbal = cells_ok && b->bal_enable && vmax > (int)b->bal_min_mv
                          && (vmax - vmin) > (int)b->bal_delta_mv;
                if (unbal) { s_state = CS_TOPBAL; s_topbal_s = 0; }
                else charge_finished(cells_ok, vmin, vmax, cmax, pk);
            }
            break;
        case CS_TOPBAL:
            s_topbal_s++;
            if (ichg > (long)b->chg_end_ma && !s_cmax) {   /* a tolto ujra rendesen tolt */
                if (++s_chg_cnt >= CHG_DETECT_S) { s_state = CS_CHARGING; s_end_cnt = 0; ev |= CHG_EV_CHG_START; }
            } else {
                s_chg_cnt = 0;
            }
            if (s_state == CS_TOPBAL &&
                (!cells_ok || (vmax - vmin) <= (int)b->bal_delta_mv || s_topbal_s >= TOPBAL_MAX_S || s_dsg)) {
                charge_finished(cells_ok, vmin, vmax, cmax, pk);
            }
            break;
    }

    /* ---- balanszolas ---- */
    /* CSAK a toltes vegen (TOPBAL: a toltoaram mar chg_end_ma alatt), NEM toltes kozben:
     * nagy toltoaram mellett a balansz-ellenallasok + FET-ek egyutt tul melegitettek a
     * panelt (bench 2026-12-21: 5 A toltes, balansz az ido 66%-aban). A Libre Solar
     * bq769x0 driver is csak nyugalomban (|I| < 0,1 A) balanszol. */
    int bal_ok = b->bal_enable && cells_ok && !s_dsg && s_state == CS_TOPBAL;
    /* SZAKASZOS balanszolas (melegedes ellen): bal_on_s BE, bal_off_s KI.
     * A KI-szakasz vegen (balansz-aram nelkuli feszultsegekkel) valaszt ujra. */
    if (!bal_ok) {
        if (s_bal && !s_rb) bal_set(0);          /* a nyugalmi balanszolast a rest_logic kezeli */
        s_bal_t = 0; s_bal_phase_on = 0; s_bal_active = 0;
    } else {
        if (s_rb) { s_rb = 0; s_rb_on = 0; s_rb_t = 0; }   /* TOPBAL atveszi */
        s_bal_t++;
        if (s_bal_phase_on) {
            if (s_bal_t >= b->bal_on_s) { bal_set(0); s_bal_phase_on = 0; s_bal_t = 0; }
        } else if (s_bal_t >= b->bal_off_s) {
            uint16_t m = bal_pick(mv, vmin);
            bal_set(m);
            s_bal_active = (m != 0);
            s_bal_phase_on = (m != 0);
            s_bal_t = 0;
        }
    }

    /* nyugalmi logika (OCV-pont, egeszseg, nyugalmi balanszolas) — csak ha a TOPBAL nem
     * dolgozik (a ket balanszolo nem irja egyszerre a bq-t) */
    if (!bal_ok) rest_logic(bq_ok, i_ma, 1u, mv, cells_ok, vmin, vmax);

    return ev;
}

int      chg_state(void)       { return s_state; }
int      chg_allow_chg(void)   { return s_state != CS_FULL && !s_cmax; }
int      chg_lowcut(void)      { return s_lowcut; }
int      chg_discharging(void) { return s_dsg; }
int      chg_busy(void)        { return s_state == CS_CHARGING || s_state == CS_TOPBAL; }
uint16_t chg_bal_mask(void)    { return s_bal; }
int      chg_balancing(void)   { return s_bal_active; }
