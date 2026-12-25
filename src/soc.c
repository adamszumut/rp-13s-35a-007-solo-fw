/* soc.c — toltottseg (OCV->SOC) + pakk-homfok (bq TS1 NTC, Beta-modell). */
#include "soc.h"
#include "bq.h"
#include "config.h"
#include "bqparam.h"

#define NTC_OPEN_MARGIN_MV 150   /* Vts >= Vbias-150 mV -> nincs NTC (szakadas) */

/* --- SOC: per-cella nyugalmi OCV (mV) -> SOC (%). Tipikus 13S Li-ion (NMC) gorbe.
 * Linearis interpolacio a pontok kozott. KÖZELÍTÉS (terheles alatt a V beesik). */
static const int OCV_MV[]  = { 3000,3300,3450,3550,3630,3680,3720,3770,3850,3950,4080,4180,4200 };
static const int OCV_SOC[] = {    0,   5,  10,  20,  30,  40,  50,  60,  70,  80,  90,  95, 100 };
#define OCV_N ((int)(sizeof(OCV_MV)/sizeof(OCV_MV[0])))

int soc_percent(long pack_mv) {
    if (pack_mv <= 0) return -1;
    int cell = (int)(pack_mv / 13);          /* atlagos cellafesz */
    if (cell <= OCV_MV[0])        return 0;
    if (cell >= OCV_MV[OCV_N - 1]) return 100;
    for (int i = 1; i < OCV_N; i++) {
        if (cell < OCV_MV[i]) {
            int dv = OCV_MV[i] - OCV_MV[i - 1];
            int ds = OCV_SOC[i] - OCV_SOC[i - 1];
            return OCV_SOC[i - 1] + (ds * (cell - OCV_MV[i - 1])) / dv;
        }
    }
    return 100;
}

/* --- coulomb-szamlalas + OCV-fuzio (lasd soc.h) --- */
#define CAP_LEARN_DSOC 40           /* legalabb ennyi % OCV-SOC valtozas a tanulashoz */
static int32_t  s_q_mas = 0;        /* toltes mA*s-ben (60 Ah = 216e6 < 2^31) */
static int32_t  s_dq_mas = 0;       /* az utolso nyugalmi horgony ota (vagatlan) */
static uint32_t s_cap = 0;          /* mAh */
static int      s_cc_ok = 0, s_anchor_soc = -1, s_rest_done = 0;
static int      s_cap_saved = 0;  /* a s_cap a SPI-flash-bol jott (nem a cap_mah default) */

static int32_t full_mas(void) { return (int32_t)s_cap * 3600; }
static void set_soc(int soc) { s_q_mas = (int32_t)s_cap * 36 * soc; }

/* Integralas: mA * ms -> mA*s, a tort-maradekot (mA*ms) megorizve, hogy a 250 ms-os kis
 * lepesek se vesszenek el. */
static int32_t s_rem_mams = 0;
void soc_cc_integrate(long ichg_ma, uint32_t dt_ms) {
    if (!s_cc_ok) return;
    if (dt_ms > 60000u) dt_ms = 60000u;               /* vedelem: elmaradt ora / tulcsordulas */
    /* egesz mp-ek es a maradek ms kulon -> nincs int32-tulcsordulas (200 A * 999 ms = 2e8) */
    int32_t d = (int32_t)ichg_ma * (int32_t)(dt_ms / 1000u);
    int32_t x = (int32_t)ichg_ma * (int32_t)(dt_ms % 1000u) + s_rem_mams;
    int32_t dx = x / 1000;
    s_rem_mams = x - dx * 1000;
    d += dx;
    s_q_mas += d; s_dq_mas += d;
    if (s_q_mas < 0) s_q_mas = 0;
    if (s_q_mas > full_mas()) s_q_mas = full_mas();
}

uint32_t soc_cc_update(uint32_t rest_s, long pack_mv) {
    uint32_t learned = 0;
    if (!s_cc_ok) {
        int sv = soc_percent(pack_mv);
        if (sv < 0) return 0;
        s_cap = cfg_get(P_CAP_MAH);
        /* mentett tanult kapacitas (SPI-flash), ha hihető: a cap_mah 50..150%-an belul */
        uint32_t sc = bqp_cap_get();
        if (sc && sc * 2u > s_cap && sc < s_cap + s_cap / 2u) { s_cap = sc; s_cap_saved = 1; }
        set_soc(sv);                          /* boot: OCV-bol (horgony csak nyugalomban) */
        s_cc_ok = 1;
    }

    if (rest_s == 0) { s_rest_done = 0; return 0; }
    if (s_rest_done || rest_s < cfg_get(P_REST_S)) return 0;

    /* nyugalmi OCV-horgony */
    int sv = soc_percent(pack_mv);
    if (sv < 0) return 0;
    if (s_anchor_soc >= 0) {
        int dsoc = sv - s_anchor_soc; if (dsoc < 0) dsoc = -dsoc;
        int32_t dq = s_dq_mas < 0 ? -s_dq_mas : s_dq_mas;
        if (dsoc >= CAP_LEARN_DSOC) {
            uint32_t est = (uint32_t)(dq / 36 / dsoc);          /* mAh = mAs/3600 * 100/dsoc */
            if (est * 2u > s_cap && est < s_cap + s_cap / 2u) {
                s_cap = (3u * s_cap + est) / 4u;
                learned = s_cap;
            }
        }
    }
    set_soc(sv);
    s_anchor_soc = sv; s_dq_mas = 0; s_rest_done = 1;
    return learned;
}

void soc_cc_full(long pack_mv) {
    int sv = soc_percent(pack_mv);
    if (s_cc_ok && sv >= 0) set_soc(sv);
}

int soc_fused(void) {
    if (!s_cc_ok || s_cap == 0) return -1;
    return (int)((s_q_mas + full_mas() / 200) / (full_mas() / 100));
}
long     soc_q_mah(void)   { return s_cc_ok ? (long)(s_q_mas / 3600) : -1; }
uint32_t soc_cap_mah(void) { return s_cap; }
int      soc_cap_from_flash(void) { return s_cap_saved; }

/* --- sajat ln(x), x>0 (libm nelkul). Tartomany-redukcio [1,2)-re + atanh-sor. --- */
static float f_ln(float x) {
    if (x <= 0.0f) return -50.0f;            /* vedelem */
    int e = 0;
    while (x >= 2.0f) { x *= 0.5f; e++; }
    while (x < 1.0f)  { x *= 2.0f; e--; }
    /* x in [1,2): ln(x) = 2*(t + t^3/3 + t^5/5 + ...), t=(x-1)/(x+1) */
    float t  = (x - 1.0f) / (x + 1.0f);
    float t2 = t * t;
    float term = t, sum = 0.0f;
    for (int k = 1; k <= 13; k += 2) { sum += term / (float)k; term *= t2; }
    return 2.0f * sum + (float)e * 0.6931472f;   /* + e*ln2 */
}

int therm_ts_centiC(int idx, int *ok) {
    if (ok) *ok = 0;
    int mv = 0;
    if (bq_ts_mv(idx, &mv) != 0) return 0;       /* TSx olvasas hiba */

    long vbias  = (long)cfg_get(P_NTC_VBIAS_MV);
    long pullup = (long)cfg_get(P_NTC_PULLUP_OHM);
    long r25    = (long)cfg_get(P_NTC_R25_OHM);
    long beta   = (long)cfg_get(P_NTC_BETA);
    /* nincs NTC / szakadas: a TS a felhuzo miatt a Vbias kozelebe all (bench: ures TS1
     * ~3,25 V -> -55,8 °C-nak latszott). NTC_OPEN_MARGIN_MV alatt a Vbias-tol = nincs NTC
     * (10k/3435 NTC-vel ez kb. -40 °C alatti "homerseklet", valos cellanal nem fordul elo). */
    if (mv <= 0 || (long)mv >= vbias - NTC_OPEN_MARGIN_MV) return 0;

    /* NTC a TSx es GND kozott, felhuzo Vbias-rol: Rntc = Rpull * Vts/(Vbias - Vts) */
    float rntc = (float)pullup * (float)mv / (float)(vbias - mv);
    if (rntc <= 0.0f) return 0;

    /* Beta: 1/T = 1/T25 + (1/Beta)*ln(Rntc/R25); T25 = 298.15 K */
    float inv_t = 1.0f / 298.15f + f_ln(rntc / (float)r25) / (float)beta;
    float tk = 1.0f / inv_t;
    float tc = tk - 273.15f;
    if (ok) *ok = 1;
    return (int)(tc * 100.0f);                   /* centi-°C */
}

int therm_centiC(int *ok) { return therm_ts_centiC(0, ok); }

/* A legalacsonyabb ervenyes homerseklet (hidegtoltes-tiltashoz). */
int therm_min_centiC(int *ok) {
    int best = 0, any = 0;
    for (int i = 0; i < 3; i++) {
        int k = 0;
        int t = therm_ts_centiC(i, &k);
        if (k && (!any || t < best)) { best = t; any = 1; }
    }
    if (ok) *ok = any;
    return best;
}

/* A legmagasabb ervenyes homerseklet a bq TS1..TS3 kozul (nem bekotott / szakadt
 * NTC kimarad). *ok=0, ha egyik sem ervenyes. */
int therm_max_centiC(int *ok) {
    int best = 0, any = 0;
    for (int i = 0; i < 3; i++) {
        int k = 0;
        int t = therm_ts_centiC(i, &k);
        if (k && (!any || t > best)) { best = t; any = 1; }
    }
    if (ok) *ok = any;
    return best;
}
