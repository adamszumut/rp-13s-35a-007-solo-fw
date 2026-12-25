/* config.h — parameter-tar (bms_custom). Minden hangolhato ertek EGY tablaban
 * (id -> {default,min,max}), belso flash ket-lapos ping-pong + CRC-vel.
 * Minden parameter uint32 -> egyseges GET/SET.
 *
 * FIGYELEM: az id-k a bms_fw-tol ELTERNEK; ezert a config MAGIC is mas
 * (config.c CFG_MAGIC), hogy egy korabbi bms_fw config-lapot ne olvasson be.
 *
 * A bq76940 VEDELMI ertekei (cella OV/UV, OCD/SCD, toltesi aram-hatar, kesleltetesek)
 * NEM itt vannak, hanem a kulso SPI-flash elejen (bqparam.h). */
#ifndef CONFIG_H
#define CONFIG_H
#include <stdint.h>

/* UJ parametert mindig a vegere tegy (id-stabilitas a flash-perzisztenciahoz). */
enum {
    P_PACK_UV_MV = 0,   /* pakk alulfeszultseg (mV) — csak figyelmeztetes */
    P_PACK_OV_MV,       /* pakk tulfeszultseg (mV) — csak figyelmeztetes */
    P_RSENSE_UOHM,      /* shunt ellenallas (µΩ) — OCD/SCD mA<->kod atvaltashoz! MERNI */
    P_OT_DEGx10,        /* tulhofok kuszob (0,1 °C; 600 = 60,0 °C) */
    P_LOG_HIGH_I_MA,    /* merites e felett -> 1 s-os naplo (mA) */
    P_SLEEP_CURRENT_MA, /* |I| ez alatt -> tetlen (alvas-jelolt) */
    P_AWAKE_TIMEOUT_S,  /* ennyi tetlen (touch/terheles nelkul) utan alvas (s) */
    P_SLEEP_LOG_S,      /* alvasban RTC-ebresztes naplohoz (s); 0 = kikapcsolva */
    P_NTC_BETA,         /* pakk-NTC Beta (K)  — homfok szamitashoz, KALIBRALNI */
    P_NTC_R25_OHM,      /* pakk-NTC nevleges @25°C (Ω) */
    P_NTC_PULLUP_OHM,   /* bq TSx felhuzo (Ω) */
    P_NTC_VBIAS_MV,     /* bq TSx bias-feszultseg (mV) */
    P_FET_ENABLE,       /* 1 = DSG/CHG engedelyezheto; 0 = csak monitor (bench-biztonsag) */
    P_DISP_TO_S,        /* kijelzo + hatter + 5V KI ennyi erintes nelkuli mp utan */
    P_MOD_DETECT,       /* 1 = kijelzo-modul jelenlet-felismeres (PB14-proba) hat; 0 = csak meri */
    P_CAP_MAH,          /* pakk-kapacitas a coulomb-szamlalashoz (mAh); a FW tanulja (RAM) */
    P_REST_S,           /* ennyi nyugalom (|I| < sleep_i_ma) utan OCV-kalibracio, cella-ellenorzes,
                           nyugalmi balanszolas (s) */
    P_RBAL_EN,          /* 1 = nyugalmi balanszolas */
    P_RBAL_DELTA_MV,    /* nyugalmi balanszolas, ha a cella-elteres (max-min) e felett (mV) */
    P_RBAL_MIN_MV,      /* nyugalmi balanszolas csak e feletti cellan (mV) */
    P_IMB_WARN_MV,      /* figyelmeztetes (E10), ha a nyugalmi cella-elteres e felett (mV) */
    P_DRIFT_MV,         /* E11: cella ennyivel esett a tobbihez kepest ket nyugalmi meres kozt (mV) */
    P_SAG_WARN_MV,      /* E12: cella ennyivel tobbet esik terhelesre a medianal (mV) */
    P_COUNT
};

void     cfg_load(void);                 /* flash-bol vagy default; ervenyt. ellen. */
int      cfg_from_defaults(void);        /* 1 ha boot-kor defaultot kellett tolteni */
uint32_t cfg_get(int id);                /* id>=P_COUNT -> 0 */
int      cfg_set(int id, uint32_t val);  /* csak RAM; range-check; 0=OK, -1=hiba */
int      cfg_commit(void);               /* RAM -> flash (ping-pong); 0=OK */
const char *cfg_name(int id);
uint32_t cfg_min(int id);
uint32_t cfg_max(int id);

#endif
