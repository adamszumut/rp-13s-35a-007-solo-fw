/* disp.c — TM1621 kijelzo (HT1621-kompat.). Atvitel a dispfactory.c-bol portolva.
 *
 * ⚠️ MEGKOTES (user, 2026-12-21): a kijelzo az 5V-railrol (PC14) megy -> ha a rail
 * KI, a FW NEM hajtja a vonalakat. Minden publikus fv elejen rail-ellenorzes
 * (pwr_rail_on()); rail nelkul azonnal visszater (no-op). A hivonak eloszor
 * pwr_rail(1)+delay kell. */
#include "regs.h"
#include "disp.h"
#include "pwr.h"

#define CS_PIN  11
#define WR_PIN  12
#define DAT_PIN 13
#define BL_PIN  10

static void d_delay(volatile uint32_t n) { while (n--) __asm__ volatile("nop"); }
#define DLY() d_delay(30)                 /* ~10 us (dispfactory igazolta) */

static void w(int pin, int v) { gpio_set(GPIOB_BASE, pin, v); }

/* bit-sorozat kiirasa MSB-elsonek (parancs/cim) */
static void t_send(uint32_t val, int nb) {
    for (int i = nb - 1; i >= 0; i--) { w(DAT_PIN, (val >> i) & 1); w(WR_PIN, 0); DLY(); w(WR_PIN, 1); DLY(); }
}
/* 4-bit adat LSB-elsonek (HT1621 RAM-nibble) */
static void t_lsb(uint32_t val, int nb) {
    for (int i = 0; i < nb; i++) { w(DAT_PIN, (val >> i) & 1); w(WR_PIN, 0); DLY(); w(WR_PIN, 1); DLY(); }
}
static void t_cmd(uint8_t c) { w(CS_PIN, 0); t_send(0b100, 3); t_send(c, 8); t_send(0, 1); w(CS_PIN, 1); }

/* nyers HT1621 parancs kikuldese (diagnosztikahoz: bias/common/test probalgatas) */
void disp_cmd(uint8_t c) {
    if (!pwr_rail_on()) return;
    t_cmd(c);
}

void disp_cal_addr(uint8_t addr, uint8_t nib) {
    if (!pwr_rail_on()) return;
    w(CS_PIN, 0);
    t_send(0b101, 3);                      /* WRITE */
    t_send(addr & 0x3F, 6);                /* 6-bit cim */
    t_lsb(nib & 0xF, 4);                   /* 1 nibble */
    w(CS_PIN, 1);
}

void disp_fill(uint8_t nib) {
    if (!pwr_rail_on()) return;
    w(CS_PIN, 0);
    t_send(0b101, 3); t_send(0, 6);
    for (int a = 0; a < 32; a++) t_lsb(nib & 0xF, 4);
    w(CS_PIN, 1);
}
void disp_clear(void) { disp_fill(0x0); }

void disp_backlight(int on) { if (!pwr_rail_on()) return; w(BL_PIN, on ? 0 : 1); }   /* active-low */

/* Rail-KI elott: CS/WR/DATA/hatter analog (nagyimpedancias) modba -> a tapolatlan
 * TM1621-et nem tapoljuk vissza a vedodiodakon at. A disp_init() visszaallitja. */
void disp_release(void) {
    gpio_mode(GPIOB_BASE, CS_PIN, 3);
    gpio_mode(GPIOB_BASE, WR_PIN, 3);
    gpio_mode(GPIOB_BASE, DAT_PIN, 3);
    gpio_mode(GPIOB_BASE, BL_PIN, 3);
}

/* ===== GYARI init-szekvencia dekodolva (standard HT1621 8-bit parancskodok) =====
 *  0x01 SYS_EN    rendszer-oszcillator BE
 *  0x03 LCD_ON    LCD-hajtas BE
 *  0x04 TIMER_DIS idozito tiltva
 *  0x05 WDT_DIS   watchdog tiltva
 *  0x08 TONE_OFF  hangkimenet ki
 *  0x18 RC256K    belso RC-oszcillator (rendszerora)
 *  0x29 BIAS      1/3 bias, 4 common   <-- a kijelzo-multiplex konfig (lasd lent)
 *  0x60           gyari capture (valoszinu TONE/freq), pontos jelentes bizonytalan
 *  0x80           gyari capture (valoszinu IRQ-config), pontos jelentes bizonytalan
 *  0xE3 NORMAL    teszt-mod elhagyasa (normal uzem)
 *
 * BIAS/COMMON parancskodok (0x2X csalad; bit0=bias 0=1/2 1=1/3; bit[3:2]=common
 * 00=2com 01=3com 10=4com) — a 'B' bench-parancs ezeket sopri vegig:
 *   1/2 bias: 2com=0x20 3com=0x24 4com=0x28
 *   1/3 bias: 2com=0x21 3com=0x25 4com=0x29 (= gyari) */
static void pins_out(void) {
    gpio_mode(GPIOB_BASE, CS_PIN, 1);
    gpio_mode(GPIOB_BASE, WR_PIN, 1);
    gpio_mode(GPIOB_BASE, DAT_PIN, 1);
    gpio_mode(GPIOB_BASE, BL_PIN, 1);
    w(CS_PIN, 1); w(WR_PIN, 1); w(DAT_PIN, 1);
}

/* GYARI bekapcsolasi sorrend (la/display1.csv, 2026-12-22): 5V-rail BE -> ~5 ms ->
 * LCD_OFF + SYS_DIS (a TM1621 alaphelyzetbe, akkor is, ha a lassan felfuto tapnal a
 * power-on reset nem futott le) -> ~85 ms -> teljes init. Ez a "reset" resz. */
void disp_pre_init(void) {
    if (!pwr_rail_on()) return;
    pins_out();
    t_cmd(0x02);                 /* LCD_OFF */
    t_cmd(0x00);                 /* SYS_DIS */
}

void disp_init(void) {
    if (!pwr_rail_on()) return;
    pins_out();
    disp_backlight(1);
    /* GYARI init-szekvencia pontosan (dispfactory.c) */
    t_cmd(0x01); t_cmd(0x03); t_cmd(0x04); t_cmd(0x05); t_cmd(0x08);
    t_cmd(0x18); t_cmd(0x29); t_cmd(0x60); t_cmd(0x80); t_cmd(0xE3);
    disp_clear();
}

/* ===== 7-szegmens renderer — VALODI szegmens-terkep (docs/kijelzo.xlsx, 2026-12-21) =====
 * A kijelzo: [1] fel-szamjegy (csak '1') | [2] kozep | [3] jobb  -> "1 _ _"  (0..199),
 * utana 4 szimbolum (°C, E, %, V). Egy TELJES szamjegy KET RAM-cimen:
 *   'abcd'-cim: bit0=a bit1=b bit2=c bit3=d
 *   'fge'-cim : bit0=f bit1=g bit2=e
 * Glass szegmens-szamozas -> szabvany: 1=a 2=f 3=b 4=g 5=e 6=c 7=d.
 *   kozep szamjegy: abcd=addr8, fge=addr9   (addr9.bit3 = a '1' az 1. helyen!)
 *   jobb  szamjegy: abcd=addr11, fge=addr10 (addr10.bit3 = ures)
 *   szimbolumok:    addr12 -> bit0=°C bit1=E bit2=% bit3=V  (DISP_SYM_*) */
static const uint8_t SEG7[10] = {   /* bit0=a,1=b,2=c,3=d,4=e,5=f,6=g */
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
};

#define ADDR_MID_ABCD   8
#define ADDR_MID_FGE    9
#define ADDR_RIGHT_FGE  10
#define ADDR_RIGHT_ABCD 11
#define ADDR_SYM        12
#define BIT_ONE         3    /* addr9.bit3 = '1' az elso (fel-)helyen */

static uint8_t nib_abcd(uint8_t s) { return (uint8_t)(s & 0x0F); }   /* a,b,c,d mar bit0..3 */
static uint8_t nib_fge(uint8_t s) {                                   /* bit0=f bit1=g bit2=e */
    return (uint8_t)(((s >> 5) & 1) | (((s >> 6) & 1) << 1) | (((s >> 4) & 1) << 2));
}

/* Teljes kiiras: one(0/1) '1' az 1.helyen, kozep/jobb (0..9 vagy -1=ures), szimbolum-bitek. */
static void render(int one, int mid, int right, uint8_t syms) {
    uint8_t ms = (mid   >= 0) ? SEG7[mid]   : 0x00;
    uint8_t rs = (right >= 0) ? SEG7[right] : 0x00;
    disp_cal_addr(ADDR_MID_ABCD,   nib_abcd(ms));
    disp_cal_addr(ADDR_MID_FGE,    (uint8_t)(nib_fge(ms) | (one ? (1u << BIT_ONE) : 0)));
    disp_cal_addr(ADDR_RIGHT_ABCD, nib_abcd(rs));
    disp_cal_addr(ADDR_RIGHT_FGE,  nib_fge(rs));
    disp_cal_addr(ADDR_SYM,        (uint8_t)(syms & 0x0F));
}

void disp_show_number(int val, uint8_t syms) {
    if (val < 0)   val = 0;
    if (val > 199) val = 199;              /* a kijelzo max: 1 + ketjegy */
    int one   = val / 100;                 /* 0 vagy 1 */
    int rem   = val % 100;
    int mid   = rem / 10;
    int right = rem % 10;
    int mid_blank = (!one && mid == 0);    /* vezeto nulla elnyomasa */
    render(one ? 1 : 0, mid_blank ? -1 : mid, right, syms);
}

void disp_show_voltage(long mv) {
    /* nincs tizedespont a glass-en + a szazas csak '1' -> egesz volt (pl. 48) + 'V' */
    long v = (mv + 500) / 1000;
    disp_show_number((int)v, DISP_SYM_V);
}
void disp_show_soc(int pct) {
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    disp_show_number(pct, DISP_SYM_PCT);   /* 100 -> hasznalja az elso '1'-et */
}
void disp_show_temp(int centiC) {
    int c = (centiC + (centiC >= 0 ? 50 : -50)) / 100;   /* egesz °C */
    disp_show_number(c, DISP_SYM_DEGC);
}
