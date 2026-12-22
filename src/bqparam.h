/* bqparam.h — a bq76940 vedelmi/toltesi ertekei a KULSO SPI-flash (W25Q16) ELEJEN.
 *
 * Elhelyezes: 0. szektor (0x000000..0x000FFF, 4 KB) = bq-parameter blokk.
 * A korpuffer-naplo ezert az 1. szektortol indul (log.c LOG_FIRST_SECT).
 *
 * Blokk v5 (little-endian, 0x000000-tol, 76 B; v5 = v4 elrendezes, uj OCD/SCD alapertekek):
 *   off  0  magic   u32  "BQP1" (0x31505142)
 *   off  4  version u16  = 5
 *   off  6  size    u16  = sizeof(bqp_t) (76)
 *   off  8  cell_ov_mv    cella tulfeszultseg (bq OV_TRIP, HW, vegso halo) [mV] 4200
 *   off 12  cell_uv_mv    cella alulfeszultseg (bq UV_TRIP, HW, vegso halo)[mV] 2900
 *   off 16  ocd_ma        kisutesi tularam (bq OCD, HW)                   [mA]
 *   off 20  scd_ma        zarlati aram (bq SCD, HW)                       [mA]
 *   off 24  chg_oc_ma     toltesi TULaram (FW; a bq-nek nincs) 0=ki        [mA]
 *   off 28  ov_delay_s    OV kesleltetes (1/2/4/8 s)                      [s]
 *   off 32  uv_delay_s    UV kesleltetes (1/4/8/16 s)                     [s]
 *   off 36  chg_end_ma    TOLTES-VEGE aram (az "also aramhatar"): ha a toltoaram
 *                          ez ala esik (30 s) -> toltes kesz, CHG FET bont.
 *                          Gyari ~1 A; lejjebb a balanszolas miatt.        [mA]
 *   off 40  bal_enable    1 = cella-balanszolas toltes kozben/vegen
 *   off 44  bal_min_mv    balanszolas csak e fole (cella)                 [mV]
 *   off 48  bal_delta_mv  balanszolas, ha cella - legkisebb cella > ez    [mV]
 *   off 52  dsg_cut_soc   merites lekapcsolas ennyi SOC-nal (csak toltes)  [%]
 *   off 56  bal_on_s      balanszolas BE-szakasz (szakaszos -> kevesebb melegedes) [s]
 *   off 60  bal_off_s     balanszolas KI-szakasz (hutes; ekkor mer es valaszt) [s]
 *   off 64  chg_max_mv    FW TOLTES-hatar (user 2026-12-22: headroom): barmely cella e
 *                          felett -> CHG bont + "tele"; <= cell_ov_mv - 30        [mV] 4150
 *   off 68  dsg_min_mv    FW KISUTES-hatar (terhelt cella, 3 s): e alatt DSG bont;
 *                          >= cell_uv_mv + 100                                   [mV] 3150
 *   off 72  crc32         CRC32 (poly 0xEDB88320) az off 0..71 bajtokra
 * Retegek: FW soft hatar (headroommal, elobb bont) -> bq HW hatar (vegso halo).
 *
 * Boot: ervenyes blokk -> ezt hasznalja (tartomanyon kivuli mezo -> default, NEM ir
 * vissza). Ervenytelen/ures/regi verzio -> szektor torles + default kiirasa.
 * SPI-flash nelkul -> forditott defaultok. */
#ifndef BQPARAM_H
#define BQPARAM_H
#include <stdint.h>

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t size;
    uint32_t cell_ov_mv;
    uint32_t cell_uv_mv;
    uint32_t ocd_ma;
    uint32_t scd_ma;
    uint32_t chg_oc_ma;
    uint32_t ov_delay_s;
    uint32_t uv_delay_s;
    uint32_t chg_end_ma;
    uint32_t bal_enable;
    uint32_t bal_min_mv;
    uint32_t bal_delta_mv;
    uint32_t dsg_cut_soc;
    uint32_t bal_on_s;
    uint32_t bal_off_s;
    uint32_t chg_max_mv;   /* v4: FW toltes-hatar (soft OV, "tele"), HEADROOM a bq OV alatt */
    uint32_t dsg_min_mv;   /* v4: FW kisutes-hatar (soft UV, terhelt), HEADROOM a bq UV felett */
    uint32_t crc;
} bqp_t;

#define BQP_ADDR   0x000000u     /* SPI-flash eleje (0. szektor) */

enum { BQP_SRC_DEFAULT = 0, BQP_SRC_FLASH = 1, BQP_SRC_WRITTEN = 2 };

int          bqp_load(int sf_ok);   /* sf_ok=0 -> csak default; visszaad: BQP_SRC_* */
const bqp_t *bqp_get(void);
int          bqp_save(const bqp_t *p); /* uj ertekek kiirasa (range-check); 0=OK */

#endif
