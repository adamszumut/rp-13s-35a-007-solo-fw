/* PC-s proba: E18 gyors melegedes, nyugtazas, 250 mA-es toltes-vege. A valodi fault.c + chg.c + bqparam.c + ui.c */
#include <stdio.h>
#include <string.h>
#include "../src/bqparam.c"
#include "../src/chg.c"
#include "../src/fault.c"
#include "../src/ui.c"
#include "../src/q15.h"
static uint8_t FL[4096];
void sf_read(uint32_t a, uint8_t *b, uint32_t n) { memcpy(b, FL + a, n); }
int  sf_write(uint32_t a, const uint8_t *b, uint32_t n) { for (uint32_t i = 0; i < n; i++) FL[a + i] &= b[i]; return 0; }
int  sf_erase_sector(uint32_t a) { (void)a; memset(FL, 0xFF, sizeof FL); return 0; }

static int cell = 3700, T[3] = { 0, 2500, 2500 }, okT[3] = { 0, 1, 1 }; static long I_ma; static uint32_t ms; static uint8_t stat;
int  bq_cell_mv(int i) { (void)i; return cell; }
long bq_pack_mv(void) { return 13L * cell; }
long bq_current_ma(void) { return I_ma; }
uint8_t bq_sys_stat(void) { return stat; }
int  bq_cell_vc(int i) { return i < 8 ? i + 1 : i < 12 ? i + 2 : 15; }
int  bq_set_balance(uint16_t m) { (void)m; return 0; }
int  therm_ts_centiC(int i, int *ok) { *ok = okT[i]; return T[i]; }
int  therm_max_centiC(int *ok) { int b = -9999; *ok = 0; for (int i = 0; i < 3; i++) if (okT[i]) { *ok = 1; if (T[i] > b) b = T[i]; } return b; }
int  therm_min_centiC(int *ok) { int b = 9999; *ok = 0; for (int i = 0; i < 3; i++) if (okT[i]) { *ok = 1; if (T[i] < b) b = T[i]; } return b; }
int  soc_percent(long p) { (void)p; return 50; }
void soc_cc_full(long p) { (void)p; }
uint32_t uptime_s(void) { return ms / 1000; }
uint32_t millis(void) { return ms; }
void delay_ms(uint32_t n) { (void)n; }
uint32_t cfg_get(int p) { switch (p) { case P_SLEEP_CURRENT_MA: return 150; case P_REST_S: return 1800; case P_RBAL_EN: return 1;
    case P_RBAL_DELTA_MV: return 30; case P_RBAL_MIN_MV: return 3800; case P_OT_DEGx10: return 600; case P_PACK_UV_MV: return 39000;
    case P_PACK_OV_MV: return 54800; case P_IMB_WARN_MV: return 100; case P_DISP_TO_S: return 10; } return 0; }
static int touch, shown = -1;
int  pwr_touch(void) { return touch; } int pwr_touch_pw_on(void) { return 1; } int pwr_touch_probe(void) { return 3; }
int  pwr_rail_on(void) { return 1; } void pwr_rail(int o) { (void)o; }
void disp_show_number(int v, uint8_t s) { shown = (s & DISP_SYM_E) ? v : -1; }
void disp_init(void) {} void disp_pre_init(void) {} void disp_clear(void) {} void disp_release(void) {} void disp_backlight(int o) { (void)o; }
void led_set(int r, int g, int b) { (void)r; (void)g; (void)b; } void led_release(void) {}

static int fails; static const char *tc = ""; static uint32_t evs;
#define CHK(c) do { if (!(c)) { fails++; printf("HIBA [%s] %s (sor %d)\n", tc, #c, __LINE__); } } while (0)
static void tick(void) { ms += 1000; fault_eval(1); evs |= chg_tick(1, I_ma, 50); }
static void run(int n) { while (n--) tick(); }
static void draw_now(void) { ui_data_t d = { 0 }; d.err_mask = fault_code_mask(0); ms += 600; ui_update(ms, &d); }
static void tap(int hold, int gap) { touch = 1; for (int t = 0; t < hold; t += 10) { ui_poll(ms); ms += 10; } touch = 0; for (int t = 0; t < gap; t += 10) { ui_poll(ms); ms += 10; } }
static void fresh(void) { s_state = CS_IDLE; s_cmax = 0; s_chg_cnt = s_end_cnt = 0; s_dsg = 0; fault_ack(); T[1] = T[2] = 2500; okT[2] = 1; cell = 3700; stat = 0; I_ma = 0; evs = 0; run(2); }
static int ramp(int sensor, int cC_per_10min, int secs) { int b = T[sensor]; for (int i = 1; i <= secs; i++) { T[sensor] = b + (int)((long)cC_per_10min * i / 600); tick(); if (fault_flags() & FF_CHG_DT) return i; } return 0; }

int main(void) {
    tc = "chg_end"; memset(FL, 0xFF, sizeof FL); bqp_load(1); CHK(bqp_get()->chg_end_ma == 250);
    { bqp_t o = *bqp_get(); o.chg_end_ma = 500; CHK(bqp_save(&o) == 0); bqp_load(1); CHK(bqp_get()->chg_end_ma == 250);
      o.chg_end_ma = 700; CHK(bqp_save(&o) == 0); bqp_load(1); CHK(bqp_get()->chg_end_ma == 700); o.chg_end_ma = 250; bqp_save(&o); }
    CHK(Q15_OFF_MA < (int)bqp_get()->chg_end_ma);
    fresh(); I_ma = 1000; run(10); CHK(chg_state() == CS_CHARGING); I_ma = 260; run(600); CHK(chg_state() == CS_CHARGING);
    evs = 0; I_ma = 240; run(28); CHK(!(evs & CHG_EV_CHG_END)); run(3); CHK(evs & CHG_EV_CHG_END);

    tc = "E18"; fresh(); I_ma = 1000; run(10); CHK(!ramp(2, 380, 7200)); CHK(T[2] > 4000);     /* valos merteknel gyorsabb, de lassu */
    fresh(); I_ma = 1000; run(10); { int t = ramp(2, 700, 1200); CHK(t > 400 && t < 470); }
    CHK(fault_code(0) == 18); CHK(!fault_chg_ok()); CHK(fault_dsg_ok()); CHK(chg_state() == CS_IDLE); CHK(evs & CHG_EV_CHG_END); CHK(chg_lb_count() == 0);
    { hev_t e; int got = 0; while (he_pop(&e)) if (!memcmp(e.tag, "DTC=", 4)) { got++; CHK((e.val >> 16) == 2); CHK((e.val & 0xFFFF) >= 500); } CHK(got == 1); }
    I_ma = 0; T[2] = 2500; run(7200); CHK(!fault_chg_ok());                                    /* lehulve is var a nyugtazasra */
    fault_ack(); tick(); CHK(fault_chg_ok()); I_ma = 1000; run(10); CHK(chg_state() == CS_CHARGING);
    tc = "E18 masik NTC"; fresh(); I_ma = 1000; run(10); CHK(ramp(1, 2000, 600) > 0);
    tc = "E18 kiugras"; fresh(); I_ma = 1000; run(60); T[2] = 3500; run(2); T[2] = 2500; run(60); CHK(fault_chg_ok());
    tc = "E18 csak tolteskor"; fresh(); CHK(!ramp(2, 2000, 600)); fresh(); I_ma = -2000; run(5); CHK(!ramp(2, 2000, 600));
    tc = "NTC kiesik"; fresh(); T[2] = 1500; I_ma = 1000; run(60); okT[2] = 0; run(30); okT[2] = 1; T[2] = 2600; run(60); CHK(fault_chg_ok());
    tc = "45 fok marad"; fresh(); I_ma = 1000; T[1] = T[2] = 4550; run(5); CHK(fault_flags() & FF_CHG_OT); fault_ack(); tick(); CHK(!fault_chg_ok());
    tc = "0 fok marad"; fresh(); T[1] = T[2] = -100; run(2); fault_ack(); tick(); CHK(!fault_chg_ok());
    tc = "UV nem nyugtazhato"; fresh(); I_ma = -1000; cell = 3100; run(5); CHK(!fault_dsg_ok()); cell = 3300; fault_ack(); run(2); CHK(!fault_dsg_ok());
    tc = "E6"; fresh(); I_ma = 9000; run(3); CHK(!fault_chg_ok()); I_ma = 0; fault_ack(); tick(); CHK(fault_chg_ok());
    tc = "E10"; fresh(); health_top(150); tick(); CHK(fault_code(0) == 10); fault_ack(); tick(); CHK(fault_code(0) == 0);

    tc = "FULL"; fresh(); I_ma = 1000; run(10); cell = 4100; I_ma = 200; run(40); CHK(chg_state() == CS_FULL && !chg_allow_chg()); CHK(chg_lb_count() == 1 && chg_lb_mode() == LB_AUTO);
    CHK(chg_restart()); CHK(chg_allow_chg()); I_ma = 1000; run(10); CHK(chg_state() == CS_CHARGING && chg_lb_mode() == LB_AUTO);
    I_ma = 200; run(40); CHK(chg_state() == CS_FULL && chg_lb_count() == 1);                   /* nem uj feltoltes */
    CHK(chg_restart()); I_ma = -2000; run(5); I_ma = 1000; run(20); I_ma = 200; run(40); CHK(chg_lb_count() == 2);
    cell = 4200; I_ma = 0; run(2); CHK(!chg_restart()); CHK(!chg_allow_chg());                 /* chg_max felett soha */

    tc = "erintes"; fresh(); health_top(150); health_set_wdg(); tick(); ui_init(); draw_now();
    tap(100, 200); tap(100, 200); tap(100, 200); CHK(!ui_ack_take());                          /* alap lapokon nem nyugtaz */
    tap(1700, 300); draw_now(); CHK(shown == 10);
    tap(100, 200); draw_now(); CHK(shown == 13); tap(100, 1000); tap(100, 1000); tap(100, 1000); CHK(!ui_ack_take());   /* lassu lapozas */
    tap(100, 1000); tap(100, 200); tap(100, 200); CHK(!ui_ack_take()); tap(100, 200); CHK(ui_ack_take()); CHK(!ui_ack_take());
    draw_now(); CHK(shown == 0); ms += 1000; draw_now(); CHK(shown == 10);                     /* fennallo hiba ujra latszik */
    tap(100, 200); tap(100, 200); tap(1700, 200); CHK(!ui_ack_take()); CHK(!d_err);            /* hosszu: kilepes */
    printf(fails ? "SIKERTELEN: %d\n" : "MINDEN PROBA RENDBEN (test_ack)\n", fails); return fails != 0;
}
