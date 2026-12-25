/* ui.c — touch + kijelzo + RGB-LED + 5V-rail. Lasd ui.h. */
#include "ui.h"
#include "disp.h"
#include "pwr.h"
#include "sys.h"
#include "config.h"

#define TOUCH_DEBOUNCE_MS 30u
#define TOUCH_LONG_MS     1500u
#define ACK_N             3u       /* hibamenu: ennyi rovid erintes = nyugtazas ... */
#define ACK_GAP_MS        800u     /* ... ha ket elengedes kozt legfeljebb ennyi telik el */
#define ACK_SHOW_MS       1000u    /* visszajelzes: ennyi ideig "E 0" */
#define DISP_REFRESH_MS   500u
#define BLINK_MS          500u
#define BAL_LED_PERIOD_MS 5300u    /* balansz-jelzes: kek villanas ... */
#define BAL_LED_ON_MS     300u     /* ... 0,3 s BE / 5 s KI (user 2026-12-23) */
#define OCD_LED_STEP_MS   200u     /* tularam: 3 x (0,2 s BE + 0,2 s KI) ... */
#define OCD_LED_PERIOD_MS 2200u    /* ... = 1,2 s, utana 1,0 s hosszu szunet */

enum { PG_TEMP = 0, PG_SOC, PG_VOLT, PG_N };

/* Hibakodok sorrendje a menuben (legsulyosabb elol) — egyezik a fault_code() prioritassal. */
static const uint8_t ERR_ORDER[] = { 4, 3, 5, 18, 7, 15, 14, 2, 1, 6, 8, 12, 11, 10, 9, 13 };
#define ERR_N ((int)sizeof(ERR_ORDER))

/* touch */
static int      t_stable = 0, t_raw = 0;
static uint32_t t_raw_since = 0, t_press_at = 0;
static int      t_long_fired = 0;

/* kijelzo/rail allapot */
static int      d_on = 0;          /* a felhasznalo szerint vilagitson */
static int      d_lit = 0;         /* a TM1621 tenylegesen inicializalva + hatter BE */
static int      d_err = 0;         /* hibakod-menu */
static int      d_err_pos = 0;     /* index az ERR_ORDER-ben (az aktualisan mutatott kod) */
static int      d_page = PG_SOC;
static uint32_t d_last_touch = 0, d_last_draw = 0;
static int      d_dirty = 1;
static uint32_t d_err_mask = 0;    /* utolso ui_update-bol */
static uint32_t d_tap_n = 0, d_tap_t = 0;         /* gyors erintesek a hibamenuben */
static uint32_t d_ack_t = 0;
static int      d_ack = 0, d_ack_show = 0;

/* kijelzo-modul jelenlet (pwr_touch_probe, 1 s-onkent) */
#define MOD_ABSENT_N  3            /* ennyi egymas utani "lebeg" proba -> NINCS modul */
#define MOD_PRESENT_N 2            /* ennyi egymas utani "hajtott" proba -> VAN modul */
#define MOD_SETTLE_MS 1000u        /* touch-IC indulasi ideje a PB15 BE utan (boot) */
static int     m_present = 1;      /* boot: feltetelezzuk, hogy bent van (a proba dont) */
static uint8_t m_cnt_abs = 0, m_cnt_pres = 0;
static int     m_last_raw = -1;

void ui_init(void) {
    t_stable = t_raw = 0;
    d_on = d_lit = d_err = 0;
    m_present = 1; m_cnt_abs = m_cnt_pres = 0; m_last_raw = -1;
}

int ui_ack_take(void) { int a = d_ack; d_ack = 0; return a; }
int ui_display_on(void) { return d_on; }
int ui_module_present(void) { return m_present; }
int ui_module_raw(void) { return m_last_raw; }

int ui_probe_tick(uint32_t now) {
    if (!pwr_touch_pw_on() || now < MOD_SETTLE_MS) return 0;
    int r = pwr_touch_probe();
    m_last_raw = r;
    if (!cfg_get(P_MOD_DETECT)) { m_present = 1; m_cnt_abs = m_cnt_pres = 0; return 0; }  /* csak mer */
    int floating = (r == PWR_TP_LVL_PU);          /* PD=0, PU=1 */
    if (floating) {
        m_cnt_pres = 0;
        if (m_present && ++m_cnt_abs >= MOD_ABSENT_N) { m_present = 0; m_cnt_abs = 0; return -1; }
    } else {
        m_cnt_abs = 0;
        if (!m_present && ++m_cnt_pres >= MOD_PRESENT_N) { m_present = 1; m_cnt_pres = 0; return +1; }
    }
    return 0;
}

/* kovetkezo aktiv kod pozicioja 'from'-tol (from-t is beleertve); -1 ha nincs aktiv */
static int err_next(int from) {
    for (int k = 0; k < ERR_N; k++) {
        int i = (from + k) % ERR_N;
        if (d_err_mask & (1u << ERR_ORDER[i])) return i;
    }
    return -1;
}

static void ev_short(uint32_t now) {
    if (!d_on)      { d_on = 1; d_err = 0; d_page = PG_SOC; }   /* sotetbol: csak bekapcsol */
    else if (d_err) {                                          /* hibamenu: kov. aktiv kod */
        int n = err_next(d_err_pos + 1);
        if (n >= 0) d_err_pos = n;
        d_tap_n = (d_tap_n && now - d_tap_t <= ACK_GAP_MS) ? d_tap_n + 1u : 1u;
        d_tap_t = now;
        if (d_tap_n >= ACK_N) { d_tap_n = 0; d_ack = 1; d_ack_show = 1; d_ack_t = now; d_err_pos = 0; }
    }
    else            { d_page = (d_page + 1) % PG_N; }
    d_last_touch = now; d_dirty = 1;
}
static void ev_long(uint32_t now) {
    d_tap_n = 0; d_ack_show = 0;
    if (d_on && d_err) {                    /* hosszu nyomas a hibamenuben -> kilepes */
        d_err = 0;
    } else {                                /* belepes a hibamenube (a legsulyosabb koddal) */
        d_on = 1; d_err = 1;
        int n = err_next(0);
        d_err_pos = (n >= 0) ? n : 0;
    }
    d_last_touch = now; d_dirty = 1;
}

void ui_poll(uint32_t now) {
    int r = m_present ? pwr_touch() : 0;          /* modul nelkul nincs touch */
    if (r != t_raw) { t_raw = r; t_raw_since = now; }
    if (t_raw != t_stable && (now - t_raw_since) >= TOUCH_DEBOUNCE_MS) {
        t_stable = t_raw;
        if (t_stable) { t_press_at = now; t_long_fired = 0; }
        else if (!t_long_fired) ev_short(now);           /* elengedes, nem volt hosszu */
    }
    if (t_stable && !t_long_fired && (now - t_press_at) >= TOUCH_LONG_MS) {
        t_long_fired = 1;
        ev_long(now);
    }
    if (t_stable) d_last_touch = now;                    /* nyomva tartas = aktivitas */
}

static void rail_on(void) {
    if (pwr_rail_on()) return;
    pwr_rail(1);
    /* gyari sorrend (la/display1.csv): ~5 ms -> LCD_OFF+SYS_DIS -> ~85 ms -> teljes init.
     * A regi 20 ms-os varakozas + reset nelkuli init lehetett a "neha sotet" kijelzo oka. */
    delay_ms(5);
    disp_pre_init();
    delay_ms(90);
    disp_init();                 /* labak kimenetre + gyari init + torles + hatter BE */
    d_lit = 1;
}
static void rail_off(void) {
    if (!pwr_rail_on()) return;
    disp_clear(); disp_backlight(0);
    led_set(0, 0, 0);
    disp_release(); led_release();   /* nincs visszatapolas a tapolatlan 5V-domenbe */
    pwr_rail(0);
    d_lit = 0;
}

void ui_all_off(void) { d_on = 0; d_err = 0; rail_off(); }

static void draw(uint32_t now, const ui_data_t *d) {
    if (d_ack_show && now - d_ack_t >= ACK_SHOW_MS) d_ack_show = 0;
    if (d_err) {
        if (d_ack_show) { disp_show_number(0, DISP_SYM_E); return; }
        /* aktiv kod; ha kozben megszunt, a kovetkezo aktiv; ha nincs egy sem: E 0 */
        int n = err_next(d_err_pos);
        if (n >= 0) d_err_pos = n;
        disp_show_number(n >= 0 ? ERR_ORDER[n] : 0, DISP_SYM_E);
        return;
    }
    switch (d_page) {
        case PG_TEMP:
            if (d->tok) {
                int c = (d->tmax_centi + (d->tmax_centi >= 0 ? 50 : -50)) / 100;
                disp_show_number(c, DISP_SYM_DEGC);      /* negativat a glass nem tud: 0 */
            } else {
                disp_show_number(0, DISP_SYM_DEGC | DISP_SYM_E);   /* nincs NTC */
            }
            break;
        case PG_SOC:
            disp_show_number(d->soc < 0 ? 0 : d->soc, DISP_SYM_PCT);
            break;
        default:
            disp_show_number((int)(((d->pack_mv > 0 ? d->pack_mv : 0) + 500) / 1000), DISP_SYM_V);
            break;
    }
}

static void led_soc(uint32_t now, int soc) {
    if (soc > 75)      led_set(1, 0, 0);
    else if (soc > 40) led_set(0, 1, 0);
    else if (soc > 10) led_set(0, 0, 1);
    else               led_set(0, 0, ((now / BLINK_MS) & 1u) ? 1 : 0);   /* piros villog */
}

void ui_update(uint32_t now, const ui_data_t *d) {
    d_err_mask = d->err_mask;

    /* idotullepes: a hibamenu 10 s utan az alap lapokra ter vissza (a kijelzo meg
     * vilagit, a szokasos 10 s utan KI); az alap lapok 10 s utan KI. */
    uint32_t to = cfg_get(P_DISP_TO_S) * 1000u;
    if (d_on && (now - d_last_touch) >= to) {
        if (d_err) { d_err = 0; d_page = PG_SOC; d_last_touch = now; d_dirty = 1; }
        else       { d_on = 0; }
    }

    /* modul nelkul nincs mit hajtani (a kijelzo ES az RGB-LED is a modulon van) -> rail KI */
    if (!m_present) { d_on = 0; d_err = 0; rail_off(); return; }

    int need_rail = d_on || d->discharging || d->balancing || d->ocd;
    if (!need_rail) { rail_off(); return; }
    rail_on();

    /* kijelzo */
    if (d_on) {
        if (!d_lit) { disp_init(); d_lit = 1; d_dirty = 1; }
        if (d_dirty || (now - d_last_draw) >= DISP_REFRESH_MS) {
            draw(now, d); d_last_draw = now; d_dirty = 0;
        }
    } else if (d_lit) {
        disp_clear(); disp_backlight(0);     /* a rail csak a LED miatt marad BE */
        d_lit = 0;
    }

    /* RGB-LED: merites -> SOC-szin; balanszolas -> rovid kek villanas; kulonben KI */
    if (d->ocd) {                                    /* tularam: 3 gyors piros villanas + szunet */
        uint32_t t = now % OCD_LED_PERIOD_MS;
        int on = (t < 3u * 2u * OCD_LED_STEP_MS) && ((t / OCD_LED_STEP_MS) % 2u == 0u);
        led_set(0, 0, on ? 1 : 0);
    }
    else if (d->discharging) led_soc(now, d->soc < 0 ? 0 : d->soc);
    else if (d->balancing)  led_set(0, ((now % BAL_LED_PERIOD_MS) < BAL_LED_ON_MS) ? 1 : 0, 0);
    else                    led_set(0, 0, 0);
}
