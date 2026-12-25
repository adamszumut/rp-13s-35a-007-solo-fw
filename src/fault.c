/* fault.c — hiba-kiertekeles a bq allapotabol + sajat (soft) kuszobokbol.
 * A homfok a bq TS1-rol jon (soc.c), nem DS18B20-rol (bms_custom: nincs 1-Wire).
 * A cella OV/UV es a toltesi aram-hatar a SPI-flash eleji bq-parameter blokkbol jon
 * (bqparam.h). A FET-engedely IRANYONKENT dol el (fault_dsg_ok / fault_chg_ok):
 * UV-nal a TOLTES maradhat (kulonben a lemerult akku nem lenne tolthető), OV-nal
 * a KISÜTÉS maradhat. */
#include "fault.h"
#include "bq.h"
#include "bqparam.h"
#include "config.h"
#include "soc.h"
#include "sys.h"
#include "chg.h"
#include "health.h"
#include "wdg.h"

/* toltes-irany elojele: BQ_CHG_SIGN (bq.h) */
#define CHGOC_TRIP_N    2u        /* ennyi egymas utani 1 s-os minta folott -> trip */
#define CHGOC_HOLD_MS   30000u    /* trip utan ennyi ideig CHG tiltva, aztan ujraprobal */

static uint8_t  s_level = FL_OK;
static uint32_t s_flags = 0;
static uint32_t s_chgoc_cnt = 0, s_chgoc_until = 0;
static int      s_chgoc_latched = 0;
#define CELL_HYST_MV    100u      /* UV/OV visszaengedesi hiszterezis */
static int      s_uv_latched = 0, s_ov_latched = 0;
#define UV_SOFT_N       3u        /* ennyi egymas utani 1 s-os minta dsg_min alatt -> DSG bont */
#define UV_RELEASE_MV   350u      /* nyugalmi cella ennyivel dsg_min felett -> nem ures (feloldas) */
static uint32_t s_uv_cnt = 0;

/* homerseklet-ablakok (Samsung 50E adatlap / Libre Solar): toltes 0..45 °C, kisutes -20..ot_degx10
 * (60 °C); feloldas TEMP_HYST_C-vel beljebb. A felso hatarhoz a LEGMELEGEBB, az alsohoz a
 * LEGHIDEGEBB ervenyes NTC szamit. Ervenyes NTC nelkul nincs hofok-tiltas (mint eddig). */
#define CHG_TMIN_C      0
#define CHG_TMAX_C      45
#define DSG_TMIN_C      (-20)
#define TEMP_HYST_C     5
/* cellameres-hihetoseg: szakadt balansz-/erzekelo-vezetek gyanuja */
#define SENSE_MIN_MV    1000
#define SENSE_MAX_MV    4500
#define SENSE_N         3u        /* ennyi egymas utani 1 s-os hihetetlen minta -> hiba */
static uint32_t s_sense_cnt = 0;
/* elozo kiertekeles jelzoi (hiszterezishez) */
static uint32_t s_prev = 0;

/* 'over': a hatar felett hiba; 'latched': mar hibas volt -> csak hyst-tel lejjebb old fel */
static int t_over(int t_centi, int lim_c, int latched)  { return t_centi > (lim_c - (latched ? TEMP_HYST_C : 0)) * 100; }
static int t_under(int t_centi, int lim_c, int latched) { return t_centi < (lim_c + (latched ? TEMP_HYST_C : 0)) * 100; }

static void raise(uint8_t *lvl, uint8_t to) { if (to > *lvl) *lvl = to; }

void fault_eval(int bq_ok) {
    uint32_t f = 0;
    uint8_t lvl = FL_OK;
    const bqp_t *bp = bqp_get();

    if (!bq_ok) {
        f |= FF_BQ_COMM;
        raise(&lvl, FL_FAULT);
    } else {
        /* bq hardveres allapot (SYS_STAT) */
        uint8_t st = bq_sys_stat();
        if (st & 0x02) { f |= FF_BQ_SCD; raise(&lvl, FL_CRITICAL); } /* zarlat */
        if (st & 0x01) { f |= FF_BQ_OCD; raise(&lvl, FL_CRITICAL); } /* tularam */
        if (st & 0x04) { f |= FF_BQ_OV;  raise(&lvl, FL_FAULT); }
        if (st & 0x20) { f |= FF_BQ_XR;  raise(&lvl, FL_FAULT); }   /* DEVICE_XREADY */
        if (st & 0x08) { f |= FF_BQ_UV;  raise(&lvl, FL_FAULT); }

        /* sajat (soft) cella-kuszobok HEADROOMMAL (user 2026-12-22), a bq HW hatarokon belul:
         *  - KISUTES-hatar dsg_min_mv (terhelt cella, UV_SOFT_N mp-ig): DSG bont. Ez a "lemerult"
         *    allapot: csak TOLTES kezdete engedi vissza (vagy ha a cella nyilvanvaloan nem ures,
         *    >= dsg_min + UV_RELEASE_MV) -> terheles-levetel utani visszaugrasra nem oszcillal.
         *  - TOLTES-hatar chg_max_mv: a NORMAL toltes-veget a chg.c kezeli ("tele"), az nem hiba.
         *    Hiba (FF_CELL_OV) csak a chg_max es a bq OV felezopontja felett: a toltes nem allt le. */
        uint32_t uv = bp->dsg_min_mv;
        uint32_t ov = (bp->chg_max_mv + bp->cell_ov_mv) / 2u;
        int vmin = 100000, vmax = 0;
        for (int i = 0; i < 13; i++) {
            int mv = bq_cell_mv(i);
            if (mv < 0) continue;
            if (mv < vmin) vmin = mv;
            if (mv > vmax) vmax = mv;
        }
        /* cellameres-hihetoseg: < 1,0 V vagy > 4,5 V egy Li-ion cellan nem valos allapot, hanem
         * szakadt erzekelo-vezetek / meresi hiba -> mindket irany tiltva (Libre Solar OPEN_WIRE) */
        if (vmax > 0 && (vmin < SENSE_MIN_MV || vmax > SENSE_MAX_MV)) {
            if (s_sense_cnt < SENSE_N) s_sense_cnt++;
        } else {
            s_sense_cnt = 0;
        }
        if (s_sense_cnt >= SENSE_N) { f |= FF_SENSE; raise(&lvl, FL_FAULT); }
        if (vmax > 0) {
            if ((uint32_t)vmin < uv) {
                if (++s_uv_cnt >= UV_SOFT_N) s_uv_latched = 1;
            } else {
                s_uv_cnt = 0;
                if (s_uv_latched && (chg_state() == CS_CHARGING || (uint32_t)vmin >= uv + UV_RELEASE_MV))
                    s_uv_latched = 0;
            }
            if ((uint32_t)vmax > ov) s_ov_latched = 1;
            else if ((uint32_t)vmax + CELL_HYST_MV <= ov) s_ov_latched = 0;
        }
        if (s_uv_latched) { f |= FF_CELL_UV; raise(&lvl, FL_FAULT); }
        if (s_ov_latched) { f |= FF_CELL_OV; raise(&lvl, FL_FAULT); }
        long pk = bq_pack_mv();
        if (pk > 0) {
            if ((uint32_t)pk < cfg_get(P_PACK_UV_MV)) { f |= FF_PACK_UV; raise(&lvl, FL_WARNING); }
            if ((uint32_t)pk > cfg_get(P_PACK_OV_MV)) { f |= FF_PACK_OV; raise(&lvl, FL_WARNING); }
        }

        /* TOLTESI aram-hatar (az aram-ablak also hatara) — FW-vedelem, a bq-nek nincs
         * hardveres toltesi OC-je. Trip: CHG FET bont CHGOC_HOLD_MS-ig, aztan ujraprobal. */
        uint32_t now = millis();
        if (s_chgoc_latched && (int32_t)(now - s_chgoc_until) >= 0) s_chgoc_latched = 0;
        long ichg = (long)BQ_CHG_SIGN * bq_current_ma();          /* + = toltes */
        if (bp->chg_oc_ma && ichg > (long)bp->chg_oc_ma) {
            if (++s_chgoc_cnt >= CHGOC_TRIP_N) {
                s_chgoc_latched = 1;
                s_chgoc_until = now + CHGOC_HOLD_MS;
            }
        } else {
            s_chgoc_cnt = 0;
        }
        if (s_chgoc_latched) { f |= FF_CHG_OC; raise(&lvl, FL_FAULT); }
    }

    /* Homerseklet-ablakok iranyonkent (TS1..3 ervenyes NTC-i, centi-°C), hiszterezissel:
     *  kisutes: legmelegebb > ot_degx10 (60 °C) -> FF_OT;  leghidegebb < -20 °C -> FF_DSG_UT
     *  toltes:  legmelegebb > 45 °C -> FF_CHG_OT;        leghidegebb < 0 °C   -> FF_CHG_UT
     * (0 °C alatti toltes litiumot valaszt ki az anodon -> maradando karosodas.) */
    {
        int okh = 0, okc = 0;
        int th = therm_max_centiC(&okh);      /* a legmelegebb NTC */
        int tl = therm_min_centiC(&okc);      /* a leghidegebb NTC */
        int dsg_tmax_c = (int)cfg_get(P_OT_DEGx10) / 10;
        if (okh && t_over(th, dsg_tmax_c, s_prev & FF_OT))   { f |= FF_OT;     raise(&lvl, FL_CRITICAL); }
        if (okh && t_over(th, CHG_TMAX_C, s_prev & FF_CHG_OT)) { f |= FF_CHG_OT; raise(&lvl, FL_FAULT); }
        if (okc && t_under(tl, CHG_TMIN_C, s_prev & FF_CHG_UT)) { f |= FF_CHG_UT; raise(&lvl, FL_FAULT); }
        if (okc && t_under(tl, DSG_TMIN_C, s_prev & FF_DSG_UT)) { f |= FF_DSG_UT; raise(&lvl, FL_FAULT); }
    }

    /* cella-egeszseg figyelmeztetesek (nem bontanak FET-et) */
    {
        uint16_t h = health_flags();
        if (h & HF_IMBAL) f |= FF_IMBAL;
        if (h & HF_DRIFT) f |= FF_DRIFT;
        if (h & HF_WEAK)  f |= FF_WEAK;
        if (h & HF_WDG)   f |= FF_WDG;
        if (h) raise(&lvl, FL_WARNING);
    }

    s_flags = f;
    s_prev  = f;
    s_level = lvl;

}

uint8_t  fault_level(void) { return s_level; }
uint32_t fault_flags(void) { return s_flags; }
int      fault_ocd_active(void) { return (s_flags & FF_BQ_OCD) != 0; }

/* Kisutes tiltva: UV, OCD/SCD, tulhő (60 °C), hideg (-20 °C), bq-kommunikacio, cellameres-hiba. */
int fault_dsg_ok(void) {
    return !(s_flags & (FF_BQ_COMM | FF_BQ_XR | FF_BQ_UV | FF_CELL_UV | FF_BQ_OCD | FF_BQ_SCD | FF_OT
                        | FF_DSG_UT | FF_SENSE));
}
/* Toltes tiltva: OV, toltesi aram-hatar, tulhő (45 °C / 60 °C), hideg (0 °C), bq-kommunikacio,
 * cellameres-hiba. */
int fault_chg_ok(void) {
    return !(s_flags & (FF_BQ_COMM | FF_BQ_XR | FF_BQ_OV | FF_CELL_OV | FF_CHG_OC | FF_OT
                        | FF_CHG_OT | FF_CHG_UT | FF_SENSE));
}

/* Hibakod a kijelzohoz (hosszu erintes). JAVASLAT — a vegleges kodlista meg nyitott.
 * Tobb aktiv hiba eseten a legsulyosabb (a lista elejen levo) latszik. */
int fault_code(int lowcut) {
    uint32_t f = s_flags;
    if (f & FF_BQ_SCD)                 return 4;   /* zarlat */
    if (f & FF_BQ_OCD)                 return 3;   /* kisutesi tularam */
    if (f & (FF_OT | FF_CHG_OT))       return 5;   /* tulmelegedes */
    if (f & (FF_BQ_COMM | FF_BQ_XR))   return 7;   /* bq nem valaszol / belso hiba (XREADY) */
    if (f & FF_SENSE)                  return 15;  /* cellameres hihetetlen (szakadt vezetek?) */
    if (f & (FF_CHG_UT | FF_DSG_UT))   return 14;  /* tul hideg (toltes < 0 °C / kisutes < -20 °C) */
    if (f & (FF_BQ_OV | FF_CELL_OV))   return 2;   /* cella tulfeszultseg */
    if (f & (FF_BQ_UV | FF_CELL_UV))   return 1;   /* cella alulfeszultseg */
    if (f & FF_CHG_OC)                 return 6;   /* toltesi tularam */
    if (lowcut)                        return 8;   /* lemerult: SOC-lekapcsolas */
    if (f & FF_WEAK)                   return 12;  /* nagy belso ellenallasu cella */
    if (f & FF_DRIFT)                  return 11;  /* onkisulo cella */
    if (f & FF_IMBAL)                  return 10;  /* cella-elteres */
    if (f & (FF_PACK_UV | FF_PACK_OV)) return 9;   /* pakk-feszultseg figyelmeztetes */
    if (f & FF_WDG)                    return 13;  /* watchdog-ujraindulas volt */
    return 0;                                      /* nincs hiba */
}

/* Az OSSZES aktiv hibakod bitmaszkja (bit n = n. kod) — a kijelzo hibamenujehez. */
uint16_t fault_code_mask(int lowcut) {
    uint32_t f = s_flags;
    uint16_t m = 0;
    if (f & (FF_BQ_UV | FF_CELL_UV))   m |= 1u << 1;
    if (f & (FF_BQ_OV | FF_CELL_OV))   m |= 1u << 2;
    if (f & FF_BQ_OCD)                 m |= 1u << 3;
    if (f & FF_BQ_SCD)                 m |= 1u << 4;
    if (f & (FF_OT | FF_CHG_OT))       m |= 1u << 5;
    if (f & FF_CHG_OC)                 m |= 1u << 6;
    if (f & (FF_BQ_COMM | FF_BQ_XR))   m |= 1u << 7;
    if (lowcut)                        m |= 1u << 8;
    if (f & (FF_PACK_UV | FF_PACK_OV)) m |= 1u << 9;
    if (f & FF_IMBAL)                  m |= 1u << 10;
    if (f & FF_DRIFT)                  m |= 1u << 11;
    if (f & FF_WEAK)                   m |= 1u << 12;
    if (f & FF_WDG)                    m |= 1u << 13;
    if (f & (FF_CHG_UT | FF_DSG_UT))   m |= 1u << 14;
    if (f & FF_SENSE)                  m |= 1u << 15;
    return m;
}

int fault_cell_uv_latched(void) { return s_uv_latched; }
int fault_cell_ov_latched(void) { return s_ov_latched; }
