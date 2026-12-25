/* bq.h — bq76940 (13S AFE) driver, I2C1 @ 0x08, CRC-s iras (poly 0x07).
 * A regiszter-tudas az esp32_bqtest/main/bq_scan.c-bol portolva (bizonyitott).
 * Cellaterkep 13S: VC9 es VC14 rovid -> {VC1..8, VC10..13, VC15}.
 * FET-hajtas: a bq SYS_CTRL2.DSG_ON/CHG_ON kozvetlenul nyitja a FET-et.
 *
 * bms_custom: a bms_fw/src/bq.c-bol, kibovitve param-alapu OCD/SCD kuszobokkel
 * (bq769x0 datasheet kodtabla + konfiguralhato shunt). */
#ifndef BQ_H
#define BQ_H
#include <stdint.h>

int  bq_init(void);              /* ADCGAIN/OFFSET + CC_CFG + ADC_EN|TEMP_SEL + CC_EN. 0=OK, -1=NACK */
int  bq_present(void);           /* 1 ha valaszol */

int  bq_cell_mv(int idx0_12);    /* fizikai cella 0..12 -> mV; -1 hiba */
long bq_pack_mv(void);           /* BAT regiszter -> mV; -1 hiba */
long bq_current_ma(void);        /* coulomb-counterbol; elojeles (+ = toltes iranyfuggo) */
void bq_set_rsense(uint32_t uohm); /* shunt a param-tarbol (bq_current_ma skalazas) */
int  bq_ts_mv(int idx0_2, int *mv); /* TS1..3 feszultseg mV-ban (NTC->°C a soc.c-ben) */

uint8_t bq_sys_stat(void);       /* OCD/SCD/OV/UV/XREADY/OVRD/CC_READY bitek */
int  bq_clear_faults(void);      /* SYS_STAT=0xFF */
int  bq_clear_stat(uint8_t bits); /* csak a megadott SYS_STAT bitek torlese */
int  bq_keepalive(void);         /* CC_EN + ADC_EN/TEMP_SEL visszairasa, ha elvesztek; 1=javitott */

/* SYS_STAT bitek */
#define BQ_STAT_OCD      0x01
#define BQ_STAT_SCD      0x02
#define BQ_STAT_OV       0x04
#define BQ_STAT_UV       0x08
#define BQ_STAT_OVRD     0x10    /* ALERT-lab kulso felulbiralas */
#define BQ_STAT_XREADY   0x20    /* belso chip-hiba: a bq MINDKET FET-et lezarja */
#define BQ_STAT_CC_READY 0x80

/* Vedelem beallitasa (csak egyszer, boot-kor). */
void bq_set_ov_uv(int ov_mv, int uv_mv, int ov_delay_s, int uv_delay_s); /* cella OV/UV trip + delay */
void bq_set_oc(int ocd_ma, int scd_ma, uint32_t rsense_uohm); /* OCD + SCD (shunt-fuggo) */

/* A ket utolso ténylegesen beirt (kerekitett) kuszob — naplozashoz/UART-hoz. */
int  bq_ocd_ma_actual(void);
int  bq_scd_ma_actual(void);

int  bq_dsg(int on);             /* kisuto FET engedely (SYS_CTRL2.DSG_ON) */
int  bq_chg(int on);             /* toltő FET engedely (SYS_CTRL2.CHG_ON) */
int  bq_fets_on(void);           /* 1 ha DSG VAGY CHG engedelyezve (SYS_CTRL2 olvasas) */
#define BQ_FET_DSG 1
#define BQ_FET_CHG 2
int  bq_fet_state(void);         /* BQ_FET_DSG | BQ_FET_CHG bitek (SYS_CTRL2 olvasas) */

int  bq_gain(void);              /* uV/LSB */
int  bq_offset(void);            /* mV */

/* Cella-balanszolas: VC-indexelt bitmaszk (bit n = CB(n+1)); 0 = minden KI. */
int  bq_set_balance(uint16_t vcmask);
int  bq_cell_vc(int idx0_12);    /* fizikai cella -> VC index (1..15) */

/* Aram-elojel: +1, ha a coulomb-counter TOLTESKOR pozitiv (bq769x0 konvencio,
 * SRP-SRN). ⚠️ Az arammeres kalibralasakor ELLENORIZNI (shunt-bekotes iranya)! */
#define BQ_CHG_SIGN (+1)

#endif
