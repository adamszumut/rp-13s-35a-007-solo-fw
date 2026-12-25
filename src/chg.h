/* chg.h — toltes/merites allapotgep + cella-balanszolas + alacsony-SOC lekapcsolas.
 *
 * Toltes (aram-alapu, I_chg = BQ_CHG_SIGN * I):
 *   IDLE --(I_chg > CHG_DETECT 3 s)--> CHARGING            [esemeny: CHG_START]
 *   CHARGING --(I_chg < chg_end_ma 30 s)--> (toltes vege)  [esemeny: CHG_END]
 *        ha meg kiegyenlitetlen a teteje -> TOPBAL (balanszolas, max 2 ora)
 *        kulonben: ha a legnagyobb cella kozel a tele-hez -> FULL, egyebkent IDLE
 *   TOPBAL --kiegyenlitve / 2 ora--> FULL vagy IDLE; --ujra toltoaram--> CHARGING
 *   FULL: CHG FET bontva (toltes kesz) amig a legnagyobb cella OV-250 mV ala nem esik.
 * Merites: I_dsg > sleep_i_ma 2 s -> DSG_START; 5 s alatta -> DSG_END.
 * Alacsony SOC: merites kozben SOC <= dsg_cut_soc 5 s-ig -> LOWCUT (kisutes tiltva,
 *   csak toltes); feloldas: uj toltes (CHARGING).
 * Balanszolas TOPBAL alatt: cella > bal_min_mv ES cella - min > bal_delta_mv;
 *   CHARGING alatt csak 1,5 A alatti toltoaramnal (10 s utan), 40 °C alatt, chg_max elott
 *   50 mV-ig: cella > rbal_min_mv ES cella - min > 30 mV; 1,8 A felett azonnal KI.
 *   SZAKASZOSAN: bal_on_s BE / bal_off_s KI (melegedes ellen); a KI-szakasz vegen
 *   valaszt ujra. Fizikailag szomszedos cellak soha nem egyszerre. */
#ifndef CHG_H
#define CHG_H
#include <stdint.h>

enum { CS_IDLE = 0, CS_CHARGING, CS_TOPBAL, CS_FULL };

/* chg_tick visszateresi esemeny-bitek (naplozashoz) */
#define CHG_EV_CHG_START (1u << 0)
#define CHG_EV_CHG_END   (1u << 1)
#define CHG_EV_DSG_START (1u << 2)
#define CHG_EV_DSG_END   (1u << 3)
#define CHG_EV_LOWCUT    (1u << 4)   /* a lekapcsolas ELOTT jelez (meg nyitott a DSG) */

/* Toltes megszakitasa hiba miatt (E18): CHARGING/TOPBAL -> IDLE, nem szamit "tele"-nek. */
void     chg_abort(void);
/* Nyugtazas: a "tele" allapot feloldasa, hogy a toltes ujraindulhasson. Ha egy cella elerte a
 * chg_max_mv-t, nem old fel. Az igy ujrainditott toltes nem szamit uj feltoltesnek. 1 = feloldva */
int      chg_restart(void);
uint32_t chg_tick(int bq_ok, long i_ma, int soc); /* 1 s-onkent; i_ma = bq_current_ma() */
int      chg_state(void);
int      chg_allow_chg(void);    /* 0 = FULL (toltes kesz) */
int      chg_lowcut(void);       /* 1 = alacsony SOC miatt a kisutes tiltva */
int      chg_discharging(void);  /* 1 = merites folyik */
int      chg_busy(void);         /* 1 = toltes/balanszolas -> ne aludjon */
uint16_t chg_bal_mask(void);     /* aktualis balansz-maszk (VC-bitek) */
int      chg_balancing(void);    /* 1 = balansz-ciklus dolgozik (BE- vagy KI-szakasz) -> LED */
int      chg_cb_active(void);    /* 1 = toltes KOZBENI balanszolas dolgozik */
uint32_t chg_bal_sec(int idx);   /* balanszolt mp a boot ota (fizikai cella 0..12) */
/* Hosszu nyugalmi balanszolas: 30 perc nyugalom utan a kiegyenlitesig (rbal_dmv/2), nem 8 oraig.
 * A FW felirasa utani 1., 2., 5., 10. befejezett feltoltes utan magatol, azutan csak kezzel.
 * Merites szunetelteti; uj toltes az automatikusat torli, a kezit nem. Ujrainditast tulel. */
enum { LB_AUTO = 1, LB_MANUAL = 2 };
void     chg_lb_init(void);      /* bqp_load() utan */
void     chg_lb_manual(int on);  /* kezi inditas / leallitas (az automatikusat is leallitja) */
int      chg_lb_mode(void);      /* 0 / LB_AUTO / LB_MANUAL */
int      chg_lb_count(void);     /* befejezett feltoltesek a felirás ota (10-nel megall) */
void     chg_bal_off(void);      /* balanszolas azonnal KI (alvas elott) */

/* Nyugalom (|I| < sleep_i_ma, nincs toltes/merites): rest_s utan OCV-pont + cella-egeszseg
 * (health.c), 12 orankent ismetelve; NYUGALMI BALANSZOLAS, ha a cella-elteres > rbal_dmv
 * (cella > rbal_min_mv), szakaszosan 50 s BE / 10 s KI, rbal_dmv/2 alatt vege, max 8 h.
 * Alvasban a bq tartja a balansz-biteket; az RTC-ebresztes (10 s) hivja a chg_rest_tick-et.
 * Toltes vegen a FW toltes-hatar (chg_max_mv, bqparam) elerese is "toltes vege". */
void     chg_rest_tick(int bq_ok, long i_ma, uint32_t dt_s); /* alvasbol (RTC-ebresztes) */
uint32_t chg_rest_s(void);       /* folyamatos nyugalom (s) */
int      chg_rest_balancing(void); /* 1 = nyugalmi balanszolas folyik (alvas elott NE kapcsold ki) */

#endif
