/* ui.h — kezelo-felulet: touch (PB14) + TM1621 kijelzo + status-RGB-LED + PC14 5V-rail.
 *
 * Kijelzo:
 *  - Sotet alapbol. Erintesre bekapcsol (hatter + kijelzo), P_DISP_TO_S (10 s) erintes
 *    nelkul kikapcsol a hatterrel egyutt.
 *  - Rovid erintes (bekapcsolt kijelzon) lapoz: homerseklet (TS1..3 max, °C) ->
 *    toltottseg (%) -> teljes pakk-feszultseg (V) -> ...
 *    (a sotet kijelzot az elso erintes csak bekapcsolja, a toltottseg lappal).
 *  - Hosszu erintes (>= 1,5 s): HIBAKOD-MENU be/ki ("E" + szam). A menuben rovid erintes
 *    a kovetkezo aktiv hibakodra lapoz; 3 GYORS rovid erintes
 *    NYUGTAZ (ui_ack_take; 1 s-ig "E 0", utana a meg fennallo hibak); 10 s erintes nelkul vissza az alap lapokra.
 * RGB-LED: TULARAM (OCD) miatti tiltas alatt PIROS: 3 gyors villanas (0,2 s BE / 0,2 s KI),
 *   majd 1 s szunet — ez minden mas LED-jelzest felulir;
 *   MERITES kozben >75% zold, >40% kek, >10% piros, <=10% pirosan villog;
 *   BALANSZOLAS kozben (nincs merites) kek villanas 0,3 s BE / 1,7 s KI.
 * 5V-rail (PC14): BE, ha a kijelzo VAGY a merites-LED kell; kulonben KI (labak analog). */
#ifndef UI_H
#define UI_H
#include <stdint.h>

typedef struct {
    int  soc;          /* 0..100, -1 = ismeretlen */
    long pack_mv;
    int  tmax_centi;   /* legmagasabb homerseklet */
    int  tok;          /* 1 = van ervenyes homerseklet */
    uint32_t err_mask; /* fault_code_mask(): bit n = n. hibakod aktiv */
    int  discharging;  /* 1 = merites -> SOC-LED */
    int  balancing;    /* 1 = balanszolas folyik -> kek villanas (0,3 s / 2 s) */
    int  ocd;          /* 1 = tularam (OCD) miatt bontott -> piros: 3 gyors villanas + hosszu szunet */
} ui_data_t;

void ui_init(void);
void ui_poll(uint32_t now);                        /* minel gyakrabban (touch mintavetel) */
void ui_update(uint32_t now, const ui_data_t *d);  /* ~100 ms-onkent: rail/kijelzo/LED */
int  ui_display_on(void);                          /* 1 = a kijelzo eppen vilagit */
int  ui_ack_take(void);                            /* 1 = nyugtazas tortent (egyszer adja vissza) */
void ui_all_off(void);                             /* alvas elott: minden KI, rail KI */

/* Kijelzo-modul jelenlet (TM1621 + RGB-LED + touch egy modulon). 1 s-onkent hivando;
 * PB14 pull-csere proba (pwr_touch_probe), 3 egymas utani "lebeg" -> nincs modul,
 * 2 "hajtott" -> van. Modul nelkul: nincs touch, kijelzo, LED, 5V-rail.
 * Visszater: +1 = modul bedugva, -1 = modul kihuzva (allapotvaltas), 0 = nincs valtozas. */
int  ui_probe_tick(uint32_t now);
int  ui_module_present(void);                      /* 1 = bent (boot-kor feltetelezett) */
int  ui_module_raw(void);                          /* utolso proba (PWR_TP_LVL_*), -1 = meg nem volt */

#endif
