/* main.c — bms_custom: onallo (CAN nelkuli) 48V BMS firmware.
 *
 * Funkciok (user, 2026-12-20/21):
 *  - KISÜTÉS + TÖLTÉS ENGEDÉLYEZÉSE iranyonkent (bq SYS_CTRL2 DSG_ON / CHG_ON):
 *    UV / OCD / SCD / alacsony SOC (dsg_cut_soc, 3%) -> csak a kisutes tiltva;
 *    OV / toltesi tularam / toltes kesz (chg_end_ma) -> csak a toltes tiltva.
 *  - bq ertekek a KULSO SPI-flash ELEJEN (0. szektor, bqparam.h); naplo az 1.-tol.
 *  - Cella-balanszolas a bq belso FET-jeivel: kis aramu toltes kozben, a toltes vegen es nyugalomban (chg.c).
 *  - Kezeles (ui.c): touch -> kijelzo 10 s-ig; rovid erintes lapoz (T max / SOC / V),
 *    hosszu erintes hibakod. Merites kozben az RGB-LED a toltottseget mutatja.
 *    Kijelzo + LED + 5V-rail KI, ha nem kell.
 *  - Naplo (ritka, esemeny-alapu): merites eleje 5x1 s, >log_hi_ma (15 A) 1 s-onkent,
 *    lekapcsolas elott, toltes kezdete/vege.
 *  - UART csak rakotott adapterrel; parameter-iras es naplo-torles nincs (console.c).
 *  - Alvas (STOP), ebresztes touch / merites / tolto radugasa (PB1). Rakotott UART-adapterrel nem alszik.
 *    A gyorsulasmero power-down.
 *
 * ⚠️ ÉLES PAKKON csak ellenorzott kuszobokkel! A shunt (P_RSENSE_UOHM) es az
 * aram-elojel (BQ_CHG_SIGN) meg nincs kalibralva. Lasd README/STATUS. */
#include "regs.h"
#include "sys.h"
#include "config.h"
#include "pwr.h"
#include "i2c.h"
#include "bq.h"
#include "bqparam.h"
#include "fault.h"
#include "soc.h"
#include "disp.h"
#include "spiflash.h"
#include "log.h"
#include "chg.h"
#include "ui.h"
#include "console.h"
#include "q15.h"
#include "wdg.h"
#include "health.h"

static long labs_l(long v) { return v < 0 ? -v : v; }

#define BQ_FAULT_RETRY_MS 10000u   /* bq OV/UV trip utan ennyi mulva SYS_STAT torles */
#define BQ_OC_RETRY_MS    60000u   /* OCD/SCD: 60 s (Libre Solar) — tartos zarlatnal ne 10 s-onkent
                                      erje uj zarlati aramlokes a FET-eket */
#define DSG_BURST_N       5u       /* merites elejen ennyi 1 s-os pillanatkep */
#define MOD_LOG_MAX       16u      /* kijelzo-modul MOD+/MOD- esemenyek bootonkent max */

static int g_sf_ok = 0;

/* ---- naplo-rekordok (CLAUDE.md: a TÍPUST a HOSSZ azonositja) ----
 *  39 B  = pillanatkep;  4 B = esemeny ASCII ("BOOT","DSG+","DSG-","CUT ","CHG+","CHG-","MOD+","MOD-","WDG ","ACK ","SLP!");
 *   8 B  = ertek-rekord: 4 ASCII tag + int32 (health.h: IMB=/DRF=/SAG=/RBL+/RBL-/LBL+/LBL-/TOP=/DTC=, CAP=) */
#define SNAP_LEN 39
static void log_snapshot(int bq_ok) {
    if (!g_sf_ok) return;
    uint8_t p[SNAP_LEN];
    int k = 0;
    long pk  = bq_ok ? bq_pack_mv()    : -1;
    long cu  = bq_ok ? bq_current_ma() :  0;
    int  soc = bq_ok ? soc_fused() : -1;          /* coulomb + OCV fuzio */
    int  tok = 0; int tc = therm_max_centiC(&tok);
    p[k++] = (uint8_t)pk; p[k++] = (uint8_t)(pk >> 8); p[k++] = (uint8_t)(pk >> 16); p[k++] = (uint8_t)(pk >> 24);
    p[k++] = (uint8_t)cu; p[k++] = (uint8_t)(cu >> 8); p[k++] = (uint8_t)(cu >> 16); p[k++] = (uint8_t)(cu >> 24);
    for (int i = 0; i < 13; i++) {
        int mv = bq_ok ? bq_cell_mv(i) : -1;
        p[k++] = (uint8_t)mv; p[k++] = (uint8_t)(mv >> 8);
    }
    p[k++] = (uint8_t)(int8_t)soc;
    int16_t t16 = tok ? (int16_t)tc : (int16_t)0x7FFF;
    p[k++] = (uint8_t)t16; p[k++] = (uint8_t)(t16 >> 8);
    p[k++] = fault_level();
    p[k++] = bq_ok ? bq_sys_stat() : 0xFF;
    log_append(p, (uint8_t)k);
}
static void log_event(const char *tag4) {
    if (!g_sf_ok) return;
    uint8_t p[4] = { (uint8_t)tag4[0], (uint8_t)tag4[1], (uint8_t)tag4[2], (uint8_t)tag4[3] };
    log_append(p, 4);
}
/* 8 B ertek-rekord: 4 ASCII tag + int32 LE (CAP=, IMB=, DRF=, SAG=, RBL+, RBL-, TOP=) */
static void log_value(const char *tag4, int32_t v) {
    if (!g_sf_ok) return;
    uint8_t p[8] = { (uint8_t)tag4[0], (uint8_t)tag4[1], (uint8_t)tag4[2], (uint8_t)tag4[3],
                     (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    log_append(p, 8);
}
/* Ertek-esemenyek a naploba + konzolra. A nyugalmi meres (IMB=), a nyugalmi balanszolas eleje/vege
 * (RBL+/RBL-) es a toltes vegi elteres (TOP=) melle TELJES pillanatkep is kerul (mind a 13 cella),
 * hogy utolag latszodjon a cellaterkep es a balanszolas hatasa. */
static int is_tag(const hev_t *e, const char *t) {
    return e->tag[0] == t[0] && e->tag[1] == t[1] && e->tag[2] == t[2] && e->tag[3] == t[3];
}
static void log_health_events(int bq_ok) {
    hev_t e;
    while (he_pop(&e)) {
        log_value(e.tag, e.val);
        con_value_event(e.tag, e.val);
        if (is_tag(&e, "IMB=") || is_tag(&e, "RBL+") || is_tag(&e, "RBL-") || is_tag(&e, "TOP="))
            log_snapshot(bq_ok);
    }
}

/* ---- FET-policy (iranyonkent) ---- */
static int g_fet_allowed = 0;        /* P_FET_ENABLE */
/* A tolto-ag Q15 FET-je (PA8) aramfuggoen kapcsol: q15.c (q15_tick 250 ms-onkent). */
static int q15_chg_allowed(int bq_ok) {
    return bq_ok && g_fet_allowed && fault_chg_ok() && chg_allow_chg();
}

static void fets_manage(int bq_ok, int cut_logged) {
    if (!bq_ok || !g_fet_allowed) { q15_off(); return; }
    int st = bq_fet_state();
    int want_dsg = fault_dsg_ok() && !chg_lowcut();
    int want_chg = fault_chg_ok() && chg_allow_chg();
    if (!want_chg) q15_off();               /* a Q15 SOHA ne maradjon BE tiltott toltesnel */
    if (((st & BQ_FET_DSG) != 0) != want_dsg) {
        if (!want_dsg && chg_discharging() && !cut_logged) {   /* lekapcsolas ELOTT naplo */
            log_event("CUT "); log_snapshot(bq_ok);
        }
        bq_dsg(want_dsg);
    }
    if (((st & BQ_FET_CHG) != 0) != want_chg) bq_chg(want_chg);
}

/* bq hardveres trip (SYS_STAT OCD/SCD/OV/UV) -> BQ_FAULT_RETRY_MS utan torles, hogy a
 * bq ujra engedje a FET-et; ha a hiba fennall, a bq ujra trippel (+ soft hiszterezis). */
/* Szelektiv torles (Libre Solar bq769x0 driver mintajara):
 *  - XREADY / OVRD_ALERT: XR_RETRY_MS utan (datasheet: nehany mp varakozas);
 *  - OCD / SCD: BQ_FAULT_RETRY_MS utan;
 *  - UV / OV: BQ_FAULT_RETRY_MS utan, de CSAK ha a soft cella-retesz mar elengedett
 *    (a cellak hiszterezissel visszajottek) -> nincs ki-be oszcillacio. */
#define XR_RETRY_MS 3000u
static uint32_t g_bqtrip_since = 0;
static int g_bqtrip = 0;
#define BQ_OC_ACK_MS 10000u   /* nyugtazott OCD/SCD: 60 s helyett 10 s, de azonnal soha (zarlat!) */
static int g_oc_ack = 0;
static void bq_trip_retry(int bq_ok, uint32_t now) {
    if (!bq_ok) return;
    uint8_t st = bq_sys_stat() & (BQ_STAT_OCD | BQ_STAT_SCD | BQ_STAT_OV | BQ_STAT_UV |
                                  BQ_STAT_OVRD | BQ_STAT_XREADY);
    if (!st) { g_bqtrip = 0; g_oc_ack = 0; return; }
    if (!g_bqtrip) { g_bqtrip = 1; g_bqtrip_since = now; return; }
    uint32_t dt = now - g_bqtrip_since;
    uint8_t clr = 0;
    if (dt >= XR_RETRY_MS)       clr |= st & (BQ_STAT_XREADY | BQ_STAT_OVRD);
    if (dt >= (g_oc_ack ? BQ_OC_ACK_MS : BQ_OC_RETRY_MS)) {
        clr |= st & (BQ_STAT_OCD | BQ_STAT_SCD);
        g_oc_ack = 0;
    }
    if (dt >= BQ_FAULT_RETRY_MS) {
        if (!fault_cell_uv_latched()) clr |= st & BQ_STAT_UV;
        if (!fault_cell_ov_latched()) clr |= st & BQ_STAT_OV;
    }
    if (clr) { bq_clear_stat(clr); g_bqtrip = 0; }   /* maradek bit -> uj ciklus */
}

/* A LIS3DH gyorsulasmero nem kell, de a panelon marad: power-down (CTRL_REG1 ODR=0).
 * A REGOUT soha nem kapcsol le, ezert egy korabbi FW (pl. a debug FW 100 Hz-es) beallitasa
 * megmaradna -> kifejezetten leallitjuk. Mindket lehetseges cimre (0x18/0x19). */
static void accel_power_down(void) {
    static const uint8_t cmd[2] = { 0x20, 0x07 };
    i2c_tx(0x19, cmd, 2);
    i2c_tx(0x18, cmd, 2);
}

/* ---- alvas-engedely ----
 * STOP-ba csak akkor megy, ha ebben a boot-ban mar latott RTC-megszakitast (onproba, ebren): enelkul a
 * watchdog alvas kozben ujrainditana. Watchdog-reset utan a kovetkezo bootig egyaltalan nem alszik.
 * Sikertelen onproba: "SLP!" a naploban, a FW ebren marad es minden mas mukodik. */
enum { SLP_UNTESTED = 0, SLP_OK, SLP_OFF };
static int g_sleep = SLP_UNTESTED;
static void sleep_state(int st) {
    g_sleep = st;
    con_sleep_text(st == SLP_OK ? "ok" : st == SLP_OFF ? "DISABLED (watchdog reset or RTC test failed)" : "not tested yet");
}
static int sleep_allowed(void) {
    if (g_sleep != SLP_UNTESTED) return g_sleep == SLP_OK;
    wdg_kick();
    int w = pwr_rtc_test(2);
    wdg_kick();
    if (w > 0 && (w & (int)PWR_WAKE_RTC)) { sleep_state(SLP_OK); return !(w & ~(int)PWR_WAKE_RTC); }
    sleep_state(SLP_OFF);
    log_event("SLP!");
    return 0;
}

/* ================= belepes ================= */
int main(void) {
    sys_init();                /* UART alapbol KI (adapter-erzekeles a console-ban) */
    cfg_load();

    pwr_init();
    q15_init();                /* PA8 kimenet, alapbol 0 (Q15 KI); a q15_tick kapcsolja */
    pwr_touch_pw(1);          /* touch-IC tap: MINDIG BE (alvasban is -> touch-ebresztes) */
    i2c_init();
    accel_power_down();

    /* SPI-flash: naplo (1. szektortol) + bq-parameter blokk (0. szektor) */
    g_sf_ok = (log_init() == 0);
    bqp_load(g_sf_ok);
    chg_lb_init();
    log_event("BOOT");

    const bqp_t *bp = bqp_get();
    int bq_ok = (bq_init() == 0);
    if (bq_ok) {
        bq_set_rsense(cfg_get(P_RSENSE_UOHM));
        bq_set_ov_uv((int)bp->cell_ov_mv, (int)bp->cell_uv_mv, (int)bp->ov_delay_s, (int)bp->uv_delay_s);
        bq_set_oc((int)bp->ocd_ma, (int)bp->scd_ma, cfg_get(P_RSENSE_UOHM));
        bq_set_balance(0);
        bq_clear_faults();
    }
    g_fet_allowed = (cfg_get(P_FET_ENABLE) != 0);

    ui_init();
    con_tick_1s(); delay_ms(5); con_tick_1s();    /* ha mar rajta az adapter: azonnal BE */

    uint32_t last_1s = 0, last_ui = 0, last_q15 = 0;
    uint32_t idle_since = millis();
    uint32_t dsg_burst = 0;

    long pk = 0, cu = 0; int soc = -1, tmax = 0, tok = 0;

    /* watchdog: minden init utan indul (a hosszabb boot-lepesek ne resetelhessenek) */
    sleep_state(SLP_UNTESTED);
    if (wdg_caused_reset()) { log_event("WDG "); health_set_wdg(); sleep_state(SLP_OFF); }
    wdg_start();

    for (;;) {
        uint32_t now = millis();
        wdg_kick();

        ui_poll(now);
        con_poll();

        /* hiba-nyugtazas: 3 gyors rovid erintes a hibamenuben, vagy 'q' a konzolon */
        if (ui_ack_take() | con_ack_take()) {
            uint32_t was = fault_code_mask(chg_lowcut());
            fault_ack();
            g_oc_ack = 1;
            int again = chg_restart();
            log_event("ACK ");
            if (uart_on()) {
                uart_puts("ACK: errors were");
                for (int i = 1; i < 32; i++) if (was & (1u << i)) { uart_puts(" E"); uart_u32((uint32_t)i); }
                uart_puts(was ? "" : " none");
                uart_puts(again ? ", FULL released\r\n" : "\r\n");
            }
        }

        if (now - last_1s >= 1000u) {
            last_1s = now;
            con_tick_1s();

            if (bq_ok) bq_keepalive();   /* CC_EN / TEMP_SEL visszairasa, ha a bq elvesztette */

            /* kijelzo-modul jelenlet (PB14 pull-csere proba); valtozas -> esemeny-naplo.
             * Laza csatlakozonal ne toltse tele a naplot: bootonkent max MOD_LOG_MAX esemeny. */
            {
                static uint8_t mod_logs = 0;
                int mev = ui_probe_tick(now);
                if (mev && mod_logs < MOD_LOG_MAX) { mod_logs++; log_event(mev > 0 ? "MOD+" : "MOD-"); }
            }
            fault_eval(bq_ok);
            pk   = bq_ok ? bq_pack_mv()    : -1;
            cu   = bq_ok ? bq_current_ma() :  0;
            tmax = therm_max_centiC(&tok);

            /* toltes/merites allapot + balanszolas + nyugalom + esemeny-naplo.
             * A SOC a coulomb-szamlalas + OCV-fuzio (soc_fused), a lekapcsolas is ebbol. */
            uint32_t ev = chg_tick(bq_ok, cu, soc_fused());
            if (bq_ok) {
                uint32_t cap = soc_cc_update(chg_rest_s(), pk);   /* integralas: 250 ms-os utem */
                if (cap) { log_value("CAP=", (int32_t)cap); bqp_cap_save(cap); }
            }
            soc  = bq_ok ? soc_fused() : -1;
            int cut_logged = 0;
            if (ev & CHG_EV_CHG_START) { log_event("CHG+"); log_snapshot(bq_ok); }
            if (ev & CHG_EV_CHG_END)   { log_event("CHG-"); log_snapshot(bq_ok); }
            if (ev & CHG_EV_DSG_START) { log_event("DSG+"); dsg_burst = DSG_BURST_N; }
            if (ev & CHG_EV_DSG_END)   { log_event("DSG-"); log_snapshot(bq_ok); }
            if (ev & CHG_EV_LOWCUT)    { log_event("CUT "); log_snapshot(bq_ok); cut_logged = 1; }
            if (dsg_burst) { dsg_burst--; log_snapshot(bq_ok); }          /* merites eleje 5x1 s */
            else if (chg_discharging() &&
                     (long)(-(long)BQ_CHG_SIGN * cu) > (long)cfg_get(P_LOG_HIGH_I_MA))
                log_snapshot(bq_ok);                                       /* > log_hi_ma (15 A): 1 s-onkent */
            log_health_events(bq_ok);

            fets_manage(bq_ok, cut_logged);
            bq_trip_retry(bq_ok, now);

            if (con_stream()) con_status_line();

            /* idle-figyelo */
            int active = (labs_l(cu) >= (long)cfg_get(P_SLEEP_CURRENT_MA))
                       || pwr_touch() || pwr_load_demand()   /* a PB1 szintje NEM: csak az ele ebreszt */
                       || uart_on()                          /* adapterrel ebren: a konzol es a naplozo hasznalhato */
                       || ui_display_on() || chg_busy() || chg_discharging()
                       || fault_ocd_active();          /* OCD: ebren marad a piros LED-jelzeshez */
            if (active) idle_since = now;
        }

        /* Q15 (PA8): gyors, 250 ms-os aram-figyeles -> tolto lehuzasakor / visszaaramnal
         * legfeljebb ~250 ms-ig marad BE (a csatlakozo ennyi ideig lehet feszultseg alatt). */
        if (now - last_q15 >= Q15_TICK_MS) {
            uint32_t dt_ms = now - last_q15;
            last_q15 = now;
            if (bq_ok) {
                long i250 = bq_current_ma();
                q15_tick(q15_chg_allowed(bq_ok), i250);
                /* coulomb-szamlalas: a bq 250 ms-onkent ad uj CC-erteket -> ugyanebben az utemben
                 * integralunk, a tenylegesen eltelt idovel (ne vesszen el 3/4 minta) */
                soc_cc_integrate((long)BQ_CHG_SIGN * i250, dt_ms);
            } else {
                q15_off();
            }
        }

        if (now - last_ui >= 100u) {
            last_ui = now;
            ui_data_t d = { soc, pk, tmax, tok, fault_code_mask(chg_lowcut()),
                            chg_discharging(), chg_balancing(), fault_ocd_active() };
            ui_update(now, &d);
        }

        /* ---- elalvas? ---- */
        if ((now - idle_since) >= cfg_get(P_AWAKE_TIMEOUT_S) * 1000u) {
            if (!sleep_allowed()) { idle_since = millis(); continue; }
            q15_off();                                    /* alvasban a Q15 SOHA BE */
            if (bq_ok && !chg_rest_balancing()) chg_bal_off();   /* a nyugalmi balansz alvasban is megy */
            ui_all_off();                                /* kijelzo/LED/5V KI */

            /* STOP: EXTI (touch/merites/toltes) ebreszt + RTC WDG_SLEEP_WAKE_S (10 s) mp-enkent:
             * watchdog-frissites, coulomb-szamlalas, nyugalmi logika (balansz, OCV, egeszseg),
             * hiba-kiertekeles. sleep_log_s > 0: ennyi alvas-mp-enkent pillanatkep a naplóba.
             * A PB15 touch_pw BE marad (GPIO STOP-ban tartja). */
            uint32_t slog_acc = 0;
            for (;;) {
                uart_flush();                             /* a konzol-sor ne vagodjon le */
                uint32_t reason = pwr_stop(WDG_SLEEP_WAKE_S);
                wdg_kick();
                if (reason & ~PWR_WAKE_RTC) break;        /* touch / merites / toltes */
                sys_add_sleep_s(WDG_SLEEP_WAKE_S);
                if (bq_ok) {
                    long ci = bq_current_ma();
                    chg_rest_tick(bq_ok, ci, WDG_SLEEP_WAKE_S);
                    soc_cc_integrate((long)BQ_CHG_SIGN * ci, WDG_SLEEP_WAKE_S * 1000u);
                    uint32_t cap = soc_cc_update(chg_rest_s(), bq_pack_mv());
                    if (cap) { log_value("CAP=", (int32_t)cap); bqp_cap_save(cap); }
                    fault_eval(bq_ok);
                    fets_manage(bq_ok, 0);
                    log_health_events(bq_ok);
                    if (labs_l(ci) >= (long)cfg_get(P_SLEEP_CURRENT_MA)) break;   /* aram indult */
                }
                uint32_t sl = cfg_get(P_SLEEP_LOG_S);
                if (sl && (slog_acc += WDG_SLEEP_WAKE_S) >= sl) { slog_acc = 0; log_snapshot(bq_ok); }
                if (pwr_touch() || pwr_load_demand()) break;
            }

            /* ---- ebredes ---- */
            if (bq_ok) { fault_eval(bq_ok); fets_manage(bq_ok, 0); }
            idle_since = millis();
            last_1s = last_ui = millis();
        }
    }
}
