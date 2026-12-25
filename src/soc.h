/* soc.h — toltottseg-becsles (OCV->SOC) + pakk-homfok (bq TS1 NTC).
 * Mindketto KÖZELÍTÉS:
 *  - a SOC nyugalmi OCV-bol szamol; terheles alatt a feszultseg beesik -> alabecsul.
 *  - a homfok a bq TSx feszultsegebol, parameterezheto NTC-modellel (Beta). KALIBRALNI. */
#ifndef SOC_H
#define SOC_H
#include <stdint.h>

int soc_percent(long pack_mv);      /* FESZULTSEG-alapu (OCV) becsles 0..100; -1 ha ervenytelen */

/* COULOMB-SZAMLALAS + OCV-fuzio (user, 2026-12-22: ne a coulomb legyen az egyetlen meres):
 *  - boot: a toltes a pakk-feszultsegbol (OCV) indul;
 *  - kozben: Q += I_chg * dt (bq coulomb-counter, + = toltes), 0..kapacitas koze vagva;
 *  - NYUGALOMBAN (rest_s utan) a Q-t az OCV-hez igazitja (a feszultseg a "horgony");
 *  - "tele" (chg.c) eseten a Q-t az akkori OCV-hez igazitja;
 *  - KAPACITAS-TANULAS: ket nyugalmi horgony kozt, ha az OCV-SOC >= 40%-ot valtozott:
 *    kap = |dQ| / |dSOC|; csak a jelenlegi 50..150%-an belul, 1/4-es sulyozassal.
 *    A tanult erteket a main.c a SPI-flash 0. szektoraba menti (bqp_cap_save), boot-kor innen
 *    indul (ha a cap_mah 50..150%-an belul van), kulonben a cap_mah-bol.
 * soc_fused(): a kijelzo, a LED, a 3%-os lekapcsolas es a napló SOC-ja. A cella-szintu
 * UV/OV vedelem ettol fuggetlenul a feszultsegeken marad. */
/* Integralas: ebren 250 ms-onkent a tenylegesen eltelt idovel (a bq 250 ms-onkent ad uj
 * coulomb-counter erteket — Libre Solar/Arduino: "legalabb 250 ms-onkent olvasd"), alvasban
 * az RTC-ebresztes 10 s-os lepesevel. */
void     soc_cc_integrate(long ichg_ma, uint32_t dt_ms);
/* 1 s-onkent: boot-init OCV-bol + nyugalmi OCV-horgony + kapacitas-tanulas; !=0: uj kapacitas mAh */
uint32_t soc_cc_update(uint32_t rest_s, long pack_mv);
void     soc_cc_full(long pack_mv);
int      soc_fused(void);           /* 0..100; -1 ha meg nincs */
long     soc_q_mah(void);           /* becsult benne levo toltes (mAh) */
uint32_t soc_cap_mah(void);         /* aktualis (tanult) kapacitas (mAh) */
int      soc_cap_from_flash(void);  /* 1: a kapacitas a mentett (SPI-flash) tanult ertek */
int therm_centiC(int *ok);          /* TS1 homfok 0,01 °C-ben; *ok=1 ha ervenyes */
int therm_ts_centiC(int idx, int *ok); /* TS1..3 (idx 0..2) */
int therm_max_centiC(int *ok);      /* a legmagasabb ervenyes TS1..3 */
int therm_min_centiC(int *ok);      /* a legalacsonyabb ervenyes TS1..3 */

#endif
