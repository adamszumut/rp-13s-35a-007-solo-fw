/* fault.h — hiba-szintek + kiertekeles (§F). A bq HARDVERES vedelme a vegso halo;
 * ez a reteg INTERPRETAL + JELENT (CAN/LED) + figyelmeztet a bq-trip ELOTT.
 * Aktuacio (FET bontas) NINCS itt: a main.c fets_manage() iranyonkent dont a
 * fault_dsg_ok()/fault_chg_ok() alapjan; a bq hardveresen is bont. */
#ifndef FAULT_H
#define FAULT_H
#include <stdint.h>

enum { FL_OK = 0, FL_WARNING = 1, FL_FAULT = 2, FL_CRITICAL = 3 };

#define FF_CELL_UV  (1u << 0)
#define FF_CELL_OV  (1u << 1)
#define FF_PACK_UV  (1u << 2)
#define FF_PACK_OV  (1u << 3)
#define FF_OT       (1u << 4)   /* KISUTESI tulhő: legmelegebb NTC > ot_degx10 (60 °C) */
#define FF_BQ_OCD   (1u << 5)
#define FF_BQ_SCD   (1u << 6)
#define FF_BQ_COMM  (1u << 7)   /* bq nem valaszol */
#define FF_BQ_OV    (1u << 8)   /* bq SYS_STAT OV */
#define FF_BQ_UV    (1u << 9)   /* bq SYS_STAT UV */
#define FF_CHG_OC   (1u << 10)  /* toltesi aram-hatar (FW, bqparam chg_oc_ma) */
#define FF_BQ_XR    (1u << 11)  /* bq SYS_STAT DEVICE_XREADY: belso hiba, a bq mindket FET-et zarja */
/* cella-egeszseg FIGYELMEZTETESEK (health.c) — a FET-eket NEM bontjak */
#define FF_IMBAL    (1u << 12)  /* E10 nyugalmi cella-elteres */
#define FF_DRIFT    (1u << 13)  /* E11 onkisulo cella */
#define FF_WEAK     (1u << 14)  /* E12 nagy belso ellenallasu cella */
#define FF_WDG      (1u << 15)  /* E13 watchdog-ujraindulas volt */
/* homerseklet-ablak iranyonkent (Libre Solar mintajara, Samsung 50E adatlap; 5 °C hiszterezis) */
#define FF_CHG_OT   (1u << 16)  /* toltes: legmelegebb NTC > 45 °C          -> E5, CHG tiltva */
#define FF_CHG_UT   (1u << 17)  /* toltes: leghidegebb NTC < 0 °C (HIDEG)   -> E14, CHG tiltva */
#define FF_DSG_UT   (1u << 18)  /* kisutes: leghidegebb NTC < -20 °C        -> E14, DSG tiltva */
#define FF_SENSE    (1u << 19)  /* E15 cellameres hihetetlen (< 1,0 V / > 4,5 V): szakadt vezetek? */

#define FF_CHG_DT   (1u << 22)  /* E18 gyors melegedes toltes kozben -> CHG tiltva NYUGTAZASIG (16/17: bms-multi) */

void     fault_ack(void);        /* nyugtazas (hibamenu 3 rovid erintes / konzol q): E18, E6, E10..E13 */
void     fault_eval(int bq_ok);  /* beolvas + kiertekel -> szint+flagek + LED */
uint8_t  fault_level(void);
uint32_t fault_flags(void);
int      fault_ocd_active(void); /* 1 = a bq tularam (OCD) miatt bontott -> piros LED-jelzes */
int      fault_dsg_ok(void);     /* 1 = a kisuto FET nyithato (nincs UV/OCD/SCD/OT/comm) */
int      fault_chg_ok(void);     /* 1 = a tolto FET nyithato (nincs OV/CHG_OC/OT/comm) */
int      fault_cell_uv_latched(void); /* 1 = soft UV-retesz all (meg nem jott vissza hiszterezissel) */
int      fault_cell_ov_latched(void); /* 1 = soft OV-retesz all */
int      fault_code(int lowcut); /* kijelzo-hibakod 0..18 (0 = nincs), lasd fault.c */
uint32_t fault_code_mask(int lowcut); /* minden aktiv kod: bit n = n. kod */

#endif
