/* health.c — cella-egeszseg figyeles. Lasd health.h. */
#include "health.h"
#include "config.h"

#define NCELL          13
#define DRIFT_MIN_S    (6u * 3600u)   /* ket nyugalmi pont kozt legalabb ennyi ido */
#define DRIFT_SOC_TOL  5              /* ... es legfeljebb ennyi % SOC-kulonbseg */
#define DRIFT_STRIKES  2u
#define WEAK_STRIKES   3u
#define IMB_CLEAR_MV   30             /* E10 feloldas: imb_warn_mv - ennyi alatt */
#define SAG_MIN_MA     3000L

static uint16_t s_flags = 0;

/* nyugalmi referencia a drift-hez */
static int16_t  s_ref_dev[NCELL];
static int      s_has_ref = 0, s_ref_soc = 0;
static uint32_t s_ref_t = 0;
static uint8_t  s_drift_strk[NCELL];
static uint8_t  s_weak_strk[NCELL];

/* esemeny-sor (a main naplozza) */
#define QN 8
static hev_t    s_q[QN];
static uint8_t  s_qh = 0, s_qt = 0;

void health_push(const char *tag4, int32_t val) {
    uint8_t n = (uint8_t)((s_qh + 1u) % QN);
    if (n == s_qt) return;                       /* tele: eldobjuk (ritka) */
    for (int i = 0; i < 4; i++) s_q[s_qh].tag[i] = tag4[i];
    s_q[s_qh].val = val;
    s_qh = n;
}
int he_pop(hev_t *e) {
    if (s_qt == s_qh) return 0;
    *e = s_q[s_qt];
    s_qt = (uint8_t)((s_qt + 1u) % QN);
    return 1;
}

uint16_t health_flags(void) { return s_flags; }
void health_set_wdg(void) { s_flags |= HF_WDG; }
void health_ack(void) {
    s_flags = 0;
    for (int i = 0; i < NCELL; i++) s_drift_strk[i] = s_weak_strk[i] = 0;
}
void health_charge_start(void) { s_flags &= (uint16_t)~HF_WDG; }

static void any_strike(const uint8_t *strk, uint8_t lim, uint16_t flag) {
    int any = 0;
    for (int i = 0; i < NCELL; i++) if (strk[i] >= lim) any = 1;
    if (any) s_flags |= flag; else s_flags &= (uint16_t)~flag;
}

void health_rest_point(const int *mv, int soc_ocv, uint32_t up_s, uint16_t bal_phys) {
    int lo = 100000, hi = 0, ilo = 0;
    long sum = 0;
    for (int i = 0; i < NCELL; i++) {
        if (mv[i] <= 0) return;                   /* hianyos meres: kihagyjuk */
        sum += mv[i];
        if (mv[i] < lo) { lo = mv[i]; ilo = i; }
        if (mv[i] > hi) hi = mv[i];
    }
    int spread = hi - lo;
    health_push("IMB=", (int32_t)(((uint32_t)ilo << 16) | (uint32_t)spread));

    int warn = (int)cfg_get(P_IMB_WARN_MV);
    if (spread >= warn) s_flags |= HF_IMBAL;
    else if (spread + IMB_CLEAR_MV < warn) s_flags &= (uint16_t)~HF_IMBAL;

    int mean = (int)(sum / NCELL);
    int16_t dev[NCELL];
    for (int i = 0; i < NCELL; i++) dev[i] = (int16_t)(mv[i] - mean);

    if (s_has_ref && (up_s - s_ref_t) >= DRIFT_MIN_S &&
        soc_ocv >= 0 && (soc_ocv - s_ref_soc <= DRIFT_SOC_TOL) && (s_ref_soc - soc_ocv <= DRIFT_SOC_TOL)) {
        int dmv = (int)cfg_get(P_DRIFT_MV);
        for (int i = 0; i < NCELL; i++) {
            if (bal_phys & (1u << i)) continue;   /* balanszolt cella: szandekosan esett */
            int drop = s_ref_dev[i] - dev[i];
            if (drop >= dmv) {
                if (s_drift_strk[i] < 255) s_drift_strk[i]++;
                health_push("DRF=", (int32_t)(((uint32_t)i << 16) | (uint32_t)drop));
            } else if (s_drift_strk[i]) {
                s_drift_strk[i]--;
            }
        }
        any_strike(s_drift_strk, DRIFT_STRIKES, HF_DRIFT);
    }
    for (int i = 0; i < NCELL; i++) s_ref_dev[i] = dev[i];
    s_ref_soc = soc_ocv; s_ref_t = up_s; s_has_ref = 1;
}

void health_sag(const int *rest_mv, const int *load_mv, long idsg_ma) {
    if (idsg_ma < SAG_MIN_MA) return;
    int sag[NCELL], srt[NCELL];
    for (int i = 0; i < NCELL; i++) {
        if (rest_mv[i] <= 0 || load_mv[i] <= 0) return;
        sag[i] = rest_mv[i] - load_mv[i];
        srt[i] = sag[i];
    }
    for (int i = 1; i < NCELL; i++) {             /* beszuro rendezes a medianhoz */
        int v = srt[i], j = i - 1;
        while (j >= 0 && srt[j] > v) { srt[j + 1] = srt[j]; j--; }
        srt[j + 1] = v;
    }
    int med = srt[NCELL / 2];
    int imax = 0;
    for (int i = 1; i < NCELL; i++) if (sag[i] > sag[imax]) imax = i;
    int extra = sag[imax] - med;
    health_push("SAG=", (int32_t)(((uint32_t)imax << 16) | (uint32_t)(extra < 0 ? 0 : extra)));

    int bad = extra >= (int)cfg_get(P_SAG_WARN_MV) && sag[imax] >= 2 * (med > 0 ? med : 1);
    for (int i = 0; i < NCELL; i++) {
        if (bad && i == imax) { if (s_weak_strk[i] < 255) s_weak_strk[i]++; }
        else if (s_weak_strk[i]) s_weak_strk[i]--;
    }
    any_strike(s_weak_strk, WEAK_STRIKES, HF_WEAK);
}

void health_top(int spread_mv) {
    health_push("TOP=", spread_mv);
    if (spread_mv >= (int)cfg_get(P_IMB_WARN_MV)) s_flags |= HF_IMBAL;
}
