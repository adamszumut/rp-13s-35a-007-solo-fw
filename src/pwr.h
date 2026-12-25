/* pwr.h — power-manager + alvo mod (Stop) a bms_custom-hoz.
 *
 * PC14 = 5V buck + CAN-izolator engedely (nagyfogyaszto-rail). A kijelzo 5V-rol
 * megy -> ebren a rail BE, alvasban KI. A STM32/bq/SPI-flash a bq REGOUT 3V3-on
 * MINDIG el -> alvasban is tud merni + SPI-flashbe naplozni (rail nelkul is).
 *
 * Ebreszto-bemenetek (EXTI): PB1=tolto radugasa (OK2, rising), PC15=Load_DEC
 * merites-igeny (falling, active-low), PB14=touch (falling, active-low).
 * A PB1-nek csak az ELE szamit: nyitott tolto-FET mellett a szintje tolto nelkul is lehet 1.
 * PB15=touch_pw: a touch-IC tap/engedely kimenete (lasd pwr_touch_pw).
 * A bq ALERT foldre van kotve -> a bq hibara NEM tud ebreszteni; alvasban a bq
 * HARDVERESEN vedi a pakkot (OV/UV/OCD/SCD). Opcionalis RTC(LSI) periodikus
 * ebresztes a naplozashoz. */
#ifndef PWR_H
#define PWR_H
#include <stdint.h>

/* ebresztesi ok-bitek (pwr_stop visszateresi erteke) */
#define PWR_WAKE_CHARGE (1u << 0)   /* PB1  */
#define PWR_WAKE_TOUCH  (1u << 1)   /* PB14 */
#define PWR_WAKE_LOAD   (1u << 2)   /* PC15 */
#define PWR_WAKE_RTC    (1u << 3)   /* RTC periodikus */

void pwr_init(void);            /* PC14 rail-kimenet (alap: KI) + ebreszto-bemenetek */
void pwr_rail(int on);          /* nagyfogyaszto-rail (PC14) be/ki */
int  pwr_rail_on(void);         /* 1 ha a PC14 5V-rail BE (kijelzo/LED hajtas engedely) */

int  pwr_load_demand(void);     /* PC15 — merites igeny (active-low) */
int  pwr_touch(void);           /* PB14 — touch/gomb (active-low) */

/* Kijelzo-modul (TM1621 + RGB-LED + touch) jelenlet-proba a PB14-en (user otlete,
 * 2026-12-22): a PB14 rovid ideig pull-down-ra, majd vissza pull-up-ra kerul.
 * Visszater: PWR_TP_LVL_PD = a szint pull-down mellett, PWR_TP_LVL_PU = pull-up mellett.
 *   PD=1 PU=1 -> a touch-IC HIGH-ra hajtja: modul BENT, nincs erintes
 *   PD=0 PU=0 -> a touch-IC LOW-ra hajtja:  modul BENT, erintes
 *   PD=0 PU=1 -> a lab LEBEG:               modul NINCS bedugva
 * Feltetel: PB15 touch_pw BE (a touch-IC tapja), kulonben a lab mindig lebeg.
 * ⚠️ HIPOTEZIS: feltetelezi, hogy a modulon a touch-IC/felhuzo erosebb a belso ~40 kOhm-os
 * pull-down-nal, es a BMS-panelon nincs sajat felhuzo a PB14-en — a padon igazolando. */
#define PWR_TP_LVL_PD 1
#define PWR_TP_LVL_PU 2
int  pwr_touch_probe(void);

void pwr_touch_pw(int on);     /* PB15 „touch_pw" — touch-IC tap/engedely be/ki */
int  pwr_touch_pw_on(void);     /* 1 ha a PB15 touch_pw HIGH */

/* STOP mod: EXTI (touch/merites/toltes) + opcionalisan RTC(LSI) rtc_s masodperc
 * (0 = nincs periodikus wake). Visszater: a PWR_WAKE_* bitek, amiken ebredt. */
uint32_t pwr_stop(uint32_t rtc_s);
/* Alvas elotti onproba: ebren (SysTick jar) varja az RTC-megszakitast, legfeljebb rtc_s + 3 mp-ig.
 * Visszater: a latott PWR_WAKE_* bitek, -1 = az RTC nem indult. */
int      pwr_rtc_test(uint32_t rtc_s);
int      pwr_rtc_failed(void);  /* 1 = az RTC nem indult -> STOP helyett konnyu alvas volt */

#endif
