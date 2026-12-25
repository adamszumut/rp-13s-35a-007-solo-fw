/* q15.h — a tolto-ag Q15 FET-jenek aramfuggo bekapcsolasa (PA8).
 *
 * Hardver (nyak1 visszafejtes): PA8 (U1.29) -> R104 -> Q11 -> Q9 -> R77 -> Q15 kapu.
 * A tolto-ag: B- -> shunt -> Q15 -> Q13 (bq CHG) -> Q14 -> F1 -> tolto-port C-.
 * A Q15 KI allapotban a tolto-port VISSZATAPLALAS elleni vedelme: a body-diodaja csak a
 * toltes iranyaba vezet. BE allapotban mindket iranyba vezet -> a pakkfeszultseg kijon a
 * tolto-csatlakozora (bench 2026-12-21: allando PA8=1 mellett nagy szikra a labortapon).
 *
 * Ezert a Q15 CSAK MAR FOLYO toltesnel kap BE-t (ekkor a body-dioda mar vezet, nincs
 * aramlokes, csak a ~0,7 V-os diodaesest valtja ki a FET R_DS(on)-ja -> kevesebb ho):
 *   BE:  toltes engedelyezett ES I_chg >= Q15_ON_MA legalabb Q15_ON_N egymas utani mintan
 *   KI:  azonnal, ha I_chg < Q15_OFF_MA (tolto lehuzva / leallt / visszaaram),
 *        vagy a toltes tiltott (hiba, FULL), vagy nincs bq-kommunikacio, vagy alvas elott.
 * Mintavetel Q15_TICK_MS-onkent (a bq coulomb-counter 250 ms-onkent frissul).
 * A mert pozitiv toltoaram maga bizonyitja a tolto jelenletet (a PB9 polaritasa nincs igazolva). */
#ifndef Q15_H
#define Q15_H

#define Q15_ON_MA      500   /* e folott (+N minta) BE (user 2026-12-23: 1000 -> 500 mA; a body-dioda
                                esese miatt az aram a dioda-uton nem mindig eri el az 1 A-t) */
#define Q15_OFF_MA     200   /* e alatt azonnal KI (hiszterezis). 2026-12-24: 300 -> 200, hogy a 250 mA-es
                                toltes-vege (chg_end_ma) alatt legyen: a Q15 KI diodaesese kulonben
                                mar ~300 mA-nel lezarna a toltest */
#define Q15_ON_N         2   /* ennyi egymas utani minta a kuszob folott */
#define Q15_TICK_MS    250u

void q15_init(void);                      /* PA8 kimenet, KI */
void q15_tick(int chg_allowed, long i_ma); /* Q15_TICK_MS-onkent; i_ma = bq_current_ma() */
void q15_off(void);                       /* azonnal KI (hiba / alvas elott) */
int  q15_is_on(void);

#endif
