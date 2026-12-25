/* PC-s proba: a valodi src/chg.c, mult bq/cella-modellel. Futtatas: test\run.cmd */
#include <stdio.h>
#include <string.h>
#include "../src/bqparam.c"
#include "../src/chg.c"
/* SPI-flash modell: az iras csak 1->0 */
static uint8_t FL[4096]; static int erases;
void sf_read(uint32_t a, uint8_t *b, uint32_t n) { memcpy(b, FL + a, n); }
int  sf_write(uint32_t a, const uint8_t *b, uint32_t n) { for (uint32_t i = 0; i < n; i++) FL[a + i] &= b[i]; return 0; }
int  sf_erase_sector(uint32_t a) { (void)a; memset(FL, 0xFF, sizeof FL); erases++; return 0; }

static double q[13];            /* cellatoltes [Ah] */
static double I_ma; static int tC = 2500, tok_ = 1, wrote_with_bad = 0;
static uint16_t hw;             /* a "bq"-ban allo balanszbitek */
static const int MAP[13] = { 1,2,3,4,5,6,7,8,10,11,12,13,15 };
static double ocv(double ah) { return 3300 + 900.0 * ah / 15.0; }
int  bq_cell_mv(int i) { return (int)(ocv(q[i]) + 0.021 * I_ma); }
long bq_pack_mv(void) { long s = 0; for (int i = 0; i < 13; i++) s += bq_cell_mv(i); return s; }
int  bq_cell_vc(int i) { return MAP[i]; }
int  bq_set_balance(uint16_t m) { hw = m; return 0; }
int  therm_max_centiC(int *ok) { *ok = tok_; return tC; }
int  soc_percent(long p) { (void)p; return 50; }
void soc_cc_full(long p) { (void)p; }
uint32_t uptime_s(void) { return 0; }
void health_rest_point(const int *m, int s, uint32_t u, uint16_t b) { (void)m; (void)s; (void)u; (void)b; }
static int sags; void health_sag(const int *a, const int *b, long c) { (void)a; (void)b; (void)c; sags++; }
void health_top(int s) { (void)s; } void health_charge_start(void) {} void health_push(const char *t, int32_t v) { (void)t; (void)v; }
uint32_t cfg_get(int p) { return p == P_SLEEP_CURRENT_MA ? 150 : p == P_REST_S ? 1800 : p == P_RBAL_EN ? 1 :
                                 p == P_RBAL_DELTA_MV ? 30 : p == P_RBAL_MIN_MV ? 3800 : 0; }
#define bp g_p

static int fails; static const char *tc = "";
#define CHK(c) do { if (!(c)) { fails++; if (fails < 20) printf("HIBA [%s] %s (sor %d)\n", tc, #c, __LINE__); } } while (0)
static double IBAL = 50;        /* feltetelezett balanszaram [mA] */
static void step(void) {
    chg_tick(1, (long)I_ma, 50);
    CHK(hw == s_bal);
    for (int i = 0; i < 13; i++) {
        int on = (hw >> (MAP[i] - 1)) & 1;
        if (i < 12 && on) CHK(!((hw >> (MAP[i + 1] - 1)) & 1));
        q[i] += I_ma / 3.6e6 - (on ? IBAL / 3.6e6 : 0);
    }
    CHK(!(hw & 0x2100));                    /* VC9/VC14 soha */
    if (hw && s_state == CS_CHARGING) { CHK(I_ma <= CB_STOP_MA); CHK(!s_dsg); }
}
static void reset(double base) {
    memset(q, 0, sizeof q); for (int i = 0; i < 13; i++) q[i] = base + (i < 5 ? 0 : 1.64);
    chg_bal_off(); s_state = CS_IDLE; s_dsg = 0; s_cmax = 0; s_cb = 0; s_cb_t = 0; s_chg_cnt = s_end_cnt = 0;
    s_rest_s = s_rb_total = 0; s_next_rp = 0; s_rest_age = 0xFFFFu; sags = 0;   /* kulonallo probak */
    s_dsg_on_cnt = s_dsg_off_cnt = 0; tC = 2500; tok_ = 1; memset(s_bal_sec, 0, sizeof s_bal_sec);
}
static int run(int n) { int any = 0; while (n--) { step(); if (hw) any++; } return any; }

static void reboot(void) { s_lb = s_lb_n = 0; g_lb_n = g_lb_mode = 0; bqp_load(1); chg_lb_init(); }
static void lb_tests(void) {
    tc = "szamlalo"; memset(FL, 0xFF, sizeof FL); reboot(); CHK(chg_lb_count() == 0);
    for (int n = 1; n <= 14; n++) {
        lb_full(100); int want = n == 1 || n == 2 || n == 5 || n == 10;
        CHK((s_lb == LB_AUTO) == want); CHK(chg_lb_count() == (n > 10 ? 10 : n));
        reboot(); CHK((s_lb == LB_AUTO) == want); CHK(chg_lb_count() == (n > 10 ? 10 : n));   /* ujrainditas */
        if (n == 7) { CHK(bqp_cap_save(14000) == 0); }
        lb_set(0, 0);
    }
    tc = "tele rések"; int e0 = erases;
    for (int i = 0; i < 300; i++) chg_lb_manual(!(i & 1));
    CHK(erases == e0 + 1); chg_lb_manual(1); reboot(); CHK(s_lb == LB_MANUAL && s_lb_n == 10 && bqp_cap_get() == 14000);
    for (uint32_t i = 0; i < 300; i++) bqp_cap_save(14000 + i % 7);                     /* a kapacitas miatti torles */
    reboot(); CHK(s_lb == LB_MANUAL && s_lb_n == 10);
    tc = "uj build"; for (uint32_t i = 0; i < BQP_LB_SLOTS; i++) FL[BQP_LB_ADDR + 8 * i] &= 0x00;
    reboot(); CHK(s_lb == 0 && s_lb_n == 0);
    for (int k = 0; k < 2; k++) {
        IBAL = k ? 100 : 50; tc = "hosszu balansz"; memset(FL, 0xFF, sizeof FL); reboot(); reset(13.2 - 1.64); I_ma = 0;
        run(1700); chg_lb_manual(1); CHK(hw == 0); int h = 0; while (s_lb && h < 400 * 3600) { step(); h++; }
        CHK(h < 400 * 3600); CHK(!s_rb && !hw); int lo = 9999, hi = 0;
        for (int i = 0; i < 13; i++) { int v = bq_cell_mv(i); if (v < lo) lo = v; if (v > hi) hi = v; }
        CHK(hi - lo <= 15); CHK(lo > 3800); CHK(chg_bal_sec(0) == 0);
        printf("hosszu balansz, IBAL=%3.0f mA: kesz %.0f h alatt, elteres %d mV\n", IBAL, h / 3600.0, hi - lo);
    }
    tc = "hosszu: szunetek"; reset(11.5); I_ma = 0; chg_lb_manual(1); run(1900); while (!hw) step();
    tC = 4100; step(); CHK(hw == 0); CHK(run(300) == 0); CHK(s_lb); tC = 2500; CHK(run(100) > 0);
    I_ma = -2000; run(5); CHK(hw == 0); CHK(run(300) == 0); CHK(s_lb == LB_MANUAL); I_ma = 0; CHK(run(1700) == 0); CHK(run(300) > 0);
    chg_lb_manual(0); chg_bal_off(); s_lb_n = 0; lb_full(100); CHK(s_lb == LB_AUTO); I_ma = 1000; run(5); CHK(s_lb == 0);
    tc = "hosszu: 3800 alatt"; reset(5); I_ma = 0; chg_lb_manual(1); CHK(run(2000) == 0); CHK(s_lb == 0);
    tc = "normal 8 h"; reset(11.5); s_rest_s = 0; s_rb_total = 0; { int on = run(24 * 3600); CHK(on >= 28800 && on < 28900); }
}

int main(void) {
    lb_tests(); memset(FL, 0xFF, sizeof FL); reboot();
    tc = "5A"; reset(9); I_ma = 5000; CHK(run(600) == 0);
    tc = "1A"; reset(9); I_ma = 1000; CHK(run(10) == 0); { int a = run(600); CHK(a > 350 && a < 420); }
    CHK(chg_cb_active()); for (int i = 0; i < 5; i++) CHK(chg_bal_sec(i) == 0);
    tc = "aramugras"; while (!hw) step(); I_ma = 1700; step(); CHK(hw || !s_bal_phase_on); while (!hw) step();
    I_ma = 2000; step(); CHK(hw == 0); I_ma = 1700; CHK(run(100) == 0); I_ma = 1000; CHK(run(100) > 0);
    tc = "meleg"; while (!hw) step(); tC = 4000; step(); CHK(hw == 0); CHK(run(60) == 0);
    tc = "nincs NTC"; tC = 2500; CHK(run(60) > 0); while (!hw) step(); tok_ = 0; step(); CHK(hw == 0); tok_ = 1;
    tc = "merites"; run(60); while (!hw) step(); I_ma = -2000; run(3); CHK(hw == 0); CHK(sags == 0); CHK(run(60) == 0);
    tc = "alacsony fesz"; reset(5); I_ma = 1000; CHK(run(600) == 0);
    tc = "kiegyenlitett"; reset(9); for (int i = 0; i < 13; i++) q[i] = 9; I_ma = 1000; CHK(run(600) == 0);
    tc = "bal_enable=0"; reset(9); bp.bal_enable = 0; CHK(run(600) == 0); bp.bal_enable = 1;
    for (int k = 0; k < 2; k++) {                       /* teljes toltes a merites utani allapotbol */
        tc = "teljes toltes"; reset(3.0); I_ma = 1000; IBAL = k ? 100 : 50; int h = 0, top_seen = 0, late = 0;
        while (s_state != CS_FULL && h < 60 * 3600) {
            if (s_state == CS_TOPBAL) { top_seen = 1; I_ma = 0; }
            int v = 0; for (int i = 0; i < 13; i++) if (bq_cell_mv(i) > v) v = bq_cell_mv(i);
            step(); h++;                                /* v: amit a tick latott */
            if (s_state == CS_CHARGING && hw && v + 50 >= 4200) late++;
        }
        CHK(top_seen); CHK(late == 0);
        double lo = 0, hi = 0; for (int i = 0; i < 13; i++) if (i < 5) lo += q[i] / 5; else hi += q[i] / 8;
        printf("IBAL=%3.0f mA: 1,64 Ah elterésbol %.2f Ah maradt, %.1f h; balansz s/cella:", IBAL, hi - lo, h / 3600.0);
        for (int i = 5; i < 13; i++) printf(" %u", (unsigned)chg_bal_sec(i)); puts("");
    }
    printf(fails ? "SIKERTELEN: %d\n" : "MINDEN PROBA RENDBEN\n", fails); return fails != 0;
}
