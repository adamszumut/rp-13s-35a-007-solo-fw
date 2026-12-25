/* health.h — cella-egeszseg figyeles (user, 2026-12-22): a FW a toltes/merites
 * elejen-vegen es nyugalomban mert cellafeszultsegekbol eszreveszi, ha "elmaszik" a pakk,
 * es FIGYELMEZTETEST ad (a FET-eket NEM bontja — arra a cella OV/UV vedelem valo).
 *
 *  E10 HF_IMBAL  nyugalmi cella-elteres (max-min) >= imb_warn_mv (vagy toltes vegen,
 *                balanszolas utan is). Feloldas: nyugalmi meres imb_warn_mv - 30 alatt.
 *  E11 HF_DRIFT  onkisulo cella: ket nyugalmi meres kozt (>= 6 h, kozel azonos SOC, +-5%)
 *                egy NEM balanszolt cella a tobbihez kepest >= drift_mv-t esett, 2x egymas
 *                utan (a jo meres csokkenti a szamlalot).
 *  E12 HF_WEAK   nagy belso ellenallasu cella: merites elejen (>= 3 A, 3 s) egy cella
 *                beesese a median beesesnel >= sag_warn_mv-tal nagyobb ES legalabb 2x
 *                akkora, 3x egymas utan.
 *  E13 HF_WDG    watchdog-ujraindulas tortent (a kovetkezo toltes kezdeteig latszik).
 *
 * Naplo: 8 B-os ertek-rekordok (4 ASCII tag + int32) a he_pop() soron at (main naplozza):
 *   "IMB=" nyugalmi elteres:  (legkisebb cella indexe << 16) | elteres mV
 *   "DRF=" cella-eltolodas:   (cella << 16) | eses mV
 *   "SAG=" merites-eleji beeses: (legjobban eso cella << 16) | tobblet a medianhoz mV
 *   "RBL+" / "RBL-" nyugalmi balanszolas eleje/vege: elteres mV
 *   "CAP=" megtanult kapacitas mAh
 *   "TOP=" toltes vegi elteres mV
 *   "DTC=" E18 gyors melegedes: (NTC indexe << 16) | emelkedes 0,01 °C (fault.c) */
#ifndef HEALTH_H
#define HEALTH_H
#include <stdint.h>

#define HF_IMBAL (1u << 0)
#define HF_DRIFT (1u << 1)
#define HF_WEAK  (1u << 2)
#define HF_WDG   (1u << 3)

typedef struct { char tag[4]; int32_t val; } hev_t;

/* nyugalmi pont (rest_s utan, aztan 12 orankent): mv[13] nyugalmi, soc_ocv %, up_s uzemido,
 * bal_phys = a legutobbi pont ota balanszolt FIZIKAI cellak bitmaszkja (0..12) */
void     health_rest_point(const int *mv, int soc_ocv, uint32_t up_s, uint16_t bal_phys);
/* merites eleje: rest_mv = utolso nyugalmi, load_mv = terhelt; idsg_ma > 0 */
void     health_sag(const int *rest_mv, const int *load_mv, long idsg_ma);
void     health_top(int spread_mv);         /* toltes vege (tele/TOPBAL utan) */
void     health_charge_start(void);         /* toltes kezdete: WDG-jelzes torlese */
void     health_set_wdg(void);
void     health_push(const char *tag4, int32_t val);
int      he_pop(hev_t *e);                  /* 1 = volt esemeny */
uint16_t health_flags(void);
void     health_ack(void);                   /* nyugtazas: E10..E13 torlese; uj meres ujra jelezhet */

#endif
