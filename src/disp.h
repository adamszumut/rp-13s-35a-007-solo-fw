/* disp.h — TM1621 (HT1621-kompat.) kijelzo-meghajto (bms_custom).
 * Atvitel: a stm32_fw/src/dispfactory.c-bol portolt, BIZONYITOTT gyari init +
 * nem-invertalt 3-wire protokoll. Labak: PB11=CS, PB12=WR, PB13=DATA,
 * PB10=hatter (active-low). A kijelzo 5V-rol megy -> a PC14 rail LEGYEN BE.
 *
 * ⚠️ SZEGMENS-TERKEP: a szamjegy -> HT1621-RAM leképezés MÉG NINCS felmérve
 * (lásd README §6 / a kijelzo-kalibracio). A disp.c-ben a DIGIT[] tabla EGY
 * ÉSSZERŰ TIPP; a tenyleges panelon KALIBRÁLNI kell (disp_fill/disp_cal_addr). */
#ifndef DISP_H
#define DISP_H
#include <stdint.h>

/* ⚠️ Minden hajto-fv NO-OP, ha a PC14 5V-rail KI (pwr_rail_on()==0): a kijelzo
 * az 5V-rolrol megy, rail nelkul nem hajtjuk a vonalakat. */
void disp_init(void);                 /* GPIO + gyari TM1621 init-szekvencia */
void disp_pre_init(void);             /* LCD_OFF+SYS_DIS (gyari sorrend: rail BE utan ~5 ms) */
void disp_release(void);             /* labak analog modba (rail-KI elott) */
void disp_cmd(uint8_t c);             /* nyers HT1621 parancs (bias/common/test probalgatas) */
void disp_backlight(int on);          /* PB10 (active-low) */
void disp_clear(void);                /* minden RAM = 0 */
void disp_fill(uint8_t nib);          /* minden RAM = nib (0xF=minden szegmens BE) — kalibraciohoz */
void disp_cal_addr(uint8_t addr, uint8_t nib); /* egyetlen RAM-cim irasa — szegmens-terkep felmeresehez */

/* Szimbolum-bitek a disp_show_number() syms parameterehez (addr12, docs/kijelzo.xlsx). */
#define DISP_SYM_DEGC  0x1   /* °C  (com0) */
#define DISP_SYM_E     0x2   /* E / Error (com1) */
#define DISP_SYM_PCT   0x4   /* %   (com2) */
#define DISP_SYM_V     0x8   /* V   (com3) */

/* Magas szintu megjelenites (valodi szegmens-terkep). A kijelzo "1 _ _" (0..199), nincs
 * tizedespont; a szazas hely csak '1'-et tud. */
void disp_show_number(int val, uint8_t syms); /* 0..199 + szimbolum-bitek (DISP_SYM_*) */
void disp_show_voltage(long mv);      /* egesz volt + 'V' (pl. 48) */
void disp_show_soc(int pct);          /* 0..100 + '%' (100 -> elso '1') */
void disp_show_temp(int centiC);      /* egesz °C + '°C' */

#endif
