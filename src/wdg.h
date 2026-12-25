/* wdg.h — fuggetlen watchdog (IWDG, LSI ~40 kHz) a bms_custom-hoz.
 *
 * Idotullepes: /256 eloosztas, RLR=4095 -> ~26 s (az LSI 30..50 kHz szorasa miatt
 * 21..35 s). Ha a FW ennyi ideig nem frissit (beragadt I2C/SPI/vegtelen ciklus),
 * az MCU ujraindul, es a boot "WDG " esemenyt ir a naplóba.
 *
 * ⚠️ Az STM32F0-n a bekapcsolt IWDG STOP modban is fut, es nem allithato le.
 * Ezert alvasban az RTC (szinten LSI) WDG_SLEEP_WAKE_S masodpercenkent felebreszti
 * az MCU-t frissitesre (lasd main.c). Az azonos orajel miatt az arany LSI-szorastol
 * fuggetlen (26 s / 10 s). */
#ifndef WDG_H
#define WDG_H
#include <stdint.h>

#define WDG_SLEEP_WAKE_S 10u    /* alvas: RTC-ebresztes ennyi mp-enkent (frissites + meres) */

void wdg_start(void);           /* IWDG indul (vissza nem kapcsolhato) */
void wdg_kick(void);            /* frissites */
int  wdg_caused_reset(void);    /* 1 = az elozo reset a watchdogtol jott (boot-kor olvasando) */

#endif
