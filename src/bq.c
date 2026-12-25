/* bq.c — bq76940 driver (I2C1 @ 0x08). Portolva: esp32_bqtest/main/bq_scan.c,
 * bővítve param-alapu OCD/SCD kuszobkel (bms_custom). */
#include "i2c.h"
#include "bq.h"
#include "sys.h"   /* delay_ms */

#define BQ_ADDR        0x08

/* --- bq769x0 regiszterek --- */
#define REG_SYS_STAT   0x00
#define REG_SYS_CTRL1  0x04
#define REG_SYS_CTRL2  0x05
#define REG_PROTECT1   0x06
#define REG_PROTECT2   0x07
#define REG_PROTECT3   0x08
#define REG_OV_TRIP    0x09
#define REG_UV_TRIP    0x0A
#define REG_CC_CFG     0x0B
#define REG_VC1_HI     0x0C
#define REG_BAT_HI     0x2A
#define REG_TS1_HI     0x2C
#define REG_CC_HI      0x32
#define REG_ADCGAIN1   0x50
#define REG_ADCOFFSET  0x51
#define REG_ADCGAIN2   0x59

#define CTRL1_ADC_EN   0x10
#define CTRL1_TEMP_SEL 0x08   /* 1 = TSx a KULSO NTC-t meri (0 = belso die-homerseklet!) */
#define CTRL2_CHG_ON   0x01
#define CTRL2_DSG_ON   0x02
#define CTRL2_CC_EN    0x40   /* coulomb-counter folyamatos meres (nelkule CC=0 -> I=0) */

/* zajszures 0 A korul (Libre Solar bq769x0 driver mintajara) */
#define I_DEADBAND_MA  10

/* CC LSB = 8.44 uV a shunton (bq769x0). */
#define CC_LSB_NV      8440

/* 13S: VC9 es VC14 rovidre zarva. Fizikai cella (0-alapu) -> VC index (1-alapu). */
static const int CELL_MAP[13] = { 1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 15 };

static int s_gain = 377;   /* uV/LSB */
static int s_offset = 49;  /* mV */
static int s_ocd_ma = 0, s_scd_ma = 0;   /* ténylegesen beallitott (kerekitett) */
static uint32_t s_rsense_uohm = 3000;     /* shunt (µΩ); main a param-tarbol allitja */

/* bq769x0 CRC-8: poly x^8+x^2+x+1 (0x07), init 0 */
static uint8_t crc8(const uint8_t *d, int n) {
    uint8_t c = 0;
    for (int i = 0; i < n; i++) {
        c ^= d[i];
        for (int b = 0; b < 8; b++)
            c = (c & 0x80) ? (uint8_t)((c << 1) ^ 0x07) : (uint8_t)(c << 1);
    }
    return c;
}

static int bq_wr(uint8_t reg, uint8_t val) {
    uint8_t cd[3] = { (uint8_t)(BQ_ADDR << 1), reg, val };   /* CRC a cim+reg+adatra */
    uint8_t b[3]  = { reg, val, crc8(cd, 3) };
    return i2c_tx(BQ_ADDR, b, 3);
}
static int bq_rd(uint8_t reg, uint8_t *v) { return i2c_rx_reg(BQ_ADDR, reg, v); }

/* 16 bites (HI,LO) regiszterpar olvasasa SZAKADASMENTESEN. A blokkolvasas ezen a
 * bq-valtozaton nem megbizhato (lasd i2c.h), ezert bajtonkent: HI, LO, majd ujra HI.
 * Ha a HI kozben valtozott (a bq frissitett), ujraolvassuk az egeszet. */
static int bq_rd16(uint8_t reg_hi, uint16_t *w) {
    uint8_t h = 0, l = 0, h2 = 0;
    for (int tries = 0; tries < 3; tries++) {
        if (bq_rd(reg_hi, &h) || bq_rd((uint8_t)(reg_hi + 1), &l) || bq_rd(reg_hi, &h2)) return -1;
        if (h == h2) break;
    }
    *w = (uint16_t)((h2 << 8) | l);   /* 3x valtozott: utolso kozelites */
    return 0;
}

int bq_present(void) { uint8_t v; return bq_rd(REG_SYS_STAT, &v) == 0; }

int bq_init(void) {
    uint8_t g1 = 0, g2 = 0, off = 0;
    if (bq_rd(REG_ADCGAIN1, &g1) != 0) return -1;   /* NACK -> pakk nelkul */
    bq_rd(REG_ADCGAIN2, &g2);
    bq_rd(REG_ADCOFFSET, &off);
    s_gain   = 365 + (((g1 & 0x0C) << 1) | ((g2 & 0xE0) >> 5));
    s_offset = (int8_t)off;
    bq_wr(REG_CC_CFG, 0x19);             /* datasheet szerint kotelezo ertek */
    /* ADC be (OV/UV vedelemhez is) + TEMP_SEL: a TS1..3 a kulso 10k NTC-t meri
     * (a bq belso 10k felhuzojan, 3,3 V). TEMP_SEL nelkul a TS a die-homerseklet. */
    bq_wr(REG_SYS_CTRL1, CTRL1_ADC_EN | CTRL1_TEMP_SEL);
    /* CC_EN: coulomb-counter folyamatos meres. Read-modify-write: a FET-bitek maradnak. */
    uint8_t c2 = 0;
    if (bq_rd(REG_SYS_CTRL2, &c2) == 0) bq_wr(REG_SYS_CTRL2, (uint8_t)(c2 | CTRL2_CC_EN));
    /* elso CC-meres max. 500 ms; TEMP_SEL-valtas utan a TS ~2 s mulva ervenyes */
    delay_ms(500);
    return 0;
}

int bq_cell_mv(int idx) {
    if (idx < 0 || idx > 12) return -1;
    int vc = CELL_MAP[idx];
    uint16_t w = 0;
    if (bq_rd16((uint8_t)(REG_VC1_HI + (vc - 1) * 2), &w)) return -1;
    int raw = w & 0x3FFF;
    return s_gain * raw / 1000 + s_offset;
}

long bq_pack_mv(void) {
    uint16_t w = 0;
    if (bq_rd16(REG_BAT_HI, &w)) return -1;
    int raw = w;
    return (4L * s_gain * raw) / 1000 + 13L * s_offset;
}

void bq_set_rsense(uint32_t uohm) { if (uohm) s_rsense_uohm = uohm; }

long bq_current_ma(void) {
    uint16_t w = 0;
    if (bq_rd16(REG_CC_HI, &w)) return 0;
    int16_t cc = (int16_t)w;
    /* I[mA] = cc * CC_LSB_nV / Rsense[µΩ]  (elojeles: toltes/kisutes iranya) */
    long ma = ((long)cc * CC_LSB_NV) / (long)s_rsense_uohm;
    if (ma > -I_DEADBAND_MA && ma < I_DEADBAND_MA) ma = 0;
    return ma;
}

int bq_ts_mv(int idx, int *mv) {
    if (idx < 0 || idx > 2 || !mv) return -1;
    uint16_t w = 0;
    if (bq_rd16((uint8_t)(REG_TS1_HI + idx * 2), &w)) return -1;
    int raw = w & 0x3FFF;
    *mv = (raw * 382) / 1000;   /* 382 uV/LSB */
    return 0;
}

uint8_t bq_sys_stat(void) { uint8_t v = 0; bq_rd(REG_SYS_STAT, &v); return v; }
int bq_clear_faults(void) { return bq_wr(REG_SYS_STAT, 0xFF); }
/* Csak a megadott SYS_STAT bitek torlese (1-et irva torlodik). */
int bq_clear_stat(uint8_t bits) { return bits ? bq_wr(REG_SYS_STAT, bits) : 0; }

void bq_set_ov_uv(int ov_mv, int uv_mv, int ov_delay_s, int uv_delay_s) {
    int ov_raw = (ov_mv - s_offset) * 1000 / s_gain;
    int uv_raw = (uv_mv - s_offset) * 1000 / s_gain + 16;   /* UV_TRIP felkerekitve (+1 kod),
                                                              * hogy ne a kertnel melyebben trippeljen */
    /* PROTECT3: UV_DELAY[7:6] = 1/4/8/16 s, OV_DELAY[5:4] = 1/2/4/8 s.
     * A kert ertekhez a legnagyobb NEM nagyobb kod (biztonsagi oldal). */
    int uvd = (uv_delay_s >= 16) ? 3 : (uv_delay_s >= 8) ? 2 : (uv_delay_s >= 4) ? 1 : 0;
    int ovd = (ov_delay_s >= 8)  ? 3 : (ov_delay_s >= 4) ? 2 : (ov_delay_s >= 2) ? 1 : 0;
    bq_wr(REG_PROTECT3, (uint8_t)((uvd << 6) | (ovd << 4)));
    bq_wr(REG_OV_TRIP, (ov_raw >> 4) & 0xFF);
    bq_wr(REG_UV_TRIP, (uv_raw >> 4) & 0xFF);
}

/* bq769x0 RSNS=1 kuszob-tablak (mV a shunton). */
static const int SCD_MV[8]  = { 44, 67, 89, 111, 133, 155, 178, 200 };
static const int OCD_MV[16] = { 17, 22, 28, 33, 39, 44, 50, 56,
                                61, 67, 72, 78, 83, 89, 94, 100 };

/* mV -> mA a shunton: I[mA] = mV * 1e6 / Rsense[uΩ]. */
static long thr_ma(int mv, uint32_t ruohm) {
    if (!ruohm) ruohm = 1500;
    return ((long)mv * 1000000L) / (long)ruohm;
}
/* A legnagyobb kod, amelynek kuszobe <= cel (biztonsagi oldal: korabban trippel).
 * Ha a cel az elso kod ala esik, az elso (legkisebb) kodot adja. */
static int pick_code(const int *tab, int n, long target_ma, uint32_t ruohm, long *actual) {
    int best = 0;
    for (int i = 0; i < n; i++) {
        long ma = thr_ma(tab[i], ruohm);
        if (ma <= target_ma) best = i;
    }
    *actual = thr_ma(tab[best], ruohm);
    return best;
}

void bq_set_oc(int ocd_ma, int scd_ma, uint32_t rsense_uohm) {
    long sa = 0, oa = 0;
    int scd = pick_code(SCD_MV, 8,  (long)scd_ma, rsense_uohm, &sa);
    int ocd = pick_code(OCD_MV, 16, (long)ocd_ma, rsense_uohm, &oa);
    s_scd_ma = (int)sa;
    s_ocd_ma = (int)oa;
    /* PROTECT1: RSNS=1(0x80) | SCD_DELAY=01(100us, 0x08) | SCD_THRESH[2:0] */
    bq_wr(REG_PROTECT1, (uint8_t)(0x80 | 0x08 | (scd & 0x07)));
    /* PROTECT2: OCD_DELAY=101(320ms, 0x50) | OCD_THRESH[3:0]. 320 ms (Libre Solar): a motor
     * inditasi aramlokese ne oldjon le, a tartos tularam igen. (Korabban 80 ms.) */
    bq_wr(REG_PROTECT2, (uint8_t)(0x50 | (ocd & 0x0F)));
}

int bq_ocd_ma_actual(void) { return s_ocd_ma; }
int bq_scd_ma_actual(void) { return s_scd_ma; }

int bq_dsg(int on) {
    uint8_t c2 = 0;
    if (bq_rd(REG_SYS_CTRL2, &c2)) return -1;   /* olvasashiba: NE irjunk 0-t (CC_EN, CHG_ON!) */
    if (on) { bq_wr(REG_SYS_STAT, 0xFF); delay_ms(50); c2 |= CTRL2_DSG_ON; }
    else    { c2 &= ~CTRL2_DSG_ON; }
    return bq_wr(REG_SYS_CTRL2, (uint8_t)(c2 | CTRL2_CC_EN));
}
int bq_chg(int on) {
    uint8_t c2 = 0;
    if (bq_rd(REG_SYS_CTRL2, &c2)) return -1;   /* olvasashiba: NE irjunk 0-t (CC_EN, DSG_ON!) */
    if (on) c2 |= CTRL2_CHG_ON; else c2 &= ~CTRL2_CHG_ON;
    return bq_wr(REG_SYS_CTRL2, (uint8_t)(c2 | CTRL2_CC_EN));
}
int bq_fet_state(void) {
    uint8_t c2 = 0;
    if (bq_rd(REG_SYS_CTRL2, &c2)) return 0;
    return ((c2 & CTRL2_DSG_ON) ? BQ_FET_DSG : 0) | ((c2 & CTRL2_CHG_ON) ? BQ_FET_CHG : 0);
}
int bq_fets_on(void) {
    uint8_t c2 = 0;
    if (bq_rd(REG_SYS_CTRL2, &c2)) return 0;
    return (c2 & (CTRL2_DSG_ON | CTRL2_CHG_ON)) ? 1 : 0;
}

/* A CC_EN es a TEMP_SEL/ADC_EN bitek ellenorzese, es visszairasa, ha elvesztek
 * (pl. bq ujraindulas / XREADY utan). Masodpercenkent hivhato. 1 = javitani kellett. */
int bq_keepalive(void) {
    int fixed = 0;
    uint8_t c1 = 0, c2 = 0;
    if (bq_rd(REG_SYS_CTRL1, &c1) == 0 &&
        (c1 & (CTRL1_ADC_EN | CTRL1_TEMP_SEL)) != (CTRL1_ADC_EN | CTRL1_TEMP_SEL)) {
        bq_wr(REG_SYS_CTRL1, (uint8_t)(c1 | CTRL1_ADC_EN | CTRL1_TEMP_SEL));
        fixed = 1;
    }
    if (bq_rd(REG_SYS_CTRL2, &c2) == 0 && !(c2 & CTRL2_CC_EN)) {
        bq_wr(REG_SYS_CTRL2, (uint8_t)(c2 | CTRL2_CC_EN));
        fixed = 1;
    }
    return fixed;
}

int bq_gain(void)   { return s_gain; }
int bq_offset(void) { return s_offset; }

/* --- Cella-balanszolas (bq76940 belso balansz-FET-ek, CELLBAL1..3 = 0x01..0x03) ---
 * A bq NEM balanszol magatol: a host allitja a CBx biteket. A bitmaszk VC-indexelt
 * (bit0 = CB1 = VC0-VC1 cella ... bit14 = CB15). A hivo felel azert, hogy szomszedos
 * cellak ne legyenek egyszerre bekapcsolva, es a rovidre zart VC9/VC14 bitje 0 legyen. */
#define REG_CELLBAL1 0x01
int bq_set_balance(uint16_t vcmask) {
    int r = 0;
    r |= bq_wr(REG_CELLBAL1,     (uint8_t)(vcmask & 0x1F));
    r |= bq_wr(REG_CELLBAL1 + 1, (uint8_t)((vcmask >> 5) & 0x1F));
    r |= bq_wr(REG_CELLBAL1 + 2, (uint8_t)((vcmask >> 10) & 0x1F));
    return r ? -1 : 0;
}
int bq_cell_vc(int idx) { return (idx >= 0 && idx < 13) ? CELL_MAP[idx] : 0; }
