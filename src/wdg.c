/* wdg.c — IWDG (lasd wdg.h). */
#include "regs.h"
#include "wdg.h"

#define IWDG_BASE   0x40003000u
#define IWDG_KR     REG32(IWDG_BASE + 0x00)
#define IWDG_PR     REG32(IWDG_BASE + 0x04)
#define IWDG_RLR    REG32(IWDG_BASE + 0x08)
#define IWDG_SR     REG32(IWDG_BASE + 0x0C)

#define RCC_CSR_REG REG32(RCC_BASE + 0x24)
#define CSR_RMVF    (1u << 24)
#define CSR_IWDGRSTF (1u << 29)

static int s_wdg_reset = -1;    /* -1 = meg nem olvastuk */

int wdg_caused_reset(void) {
    if (s_wdg_reset < 0) {
        s_wdg_reset = (RCC_CSR_REG & CSR_IWDGRSTF) ? 1 : 0;
        RCC_CSR_REG |= CSR_RMVF;            /* reset-ok jelzok torlese */
    }
    return s_wdg_reset;
}

void wdg_start(void) {
    (void)wdg_caused_reset();               /* a jelzot a torles elott rogzitjuk */
    IWDG_KR = 0xCCCC;                       /* inditas (az LSI-t is bekapcsolja) */
    IWDG_KR = 0x5555;                       /* PR/RLR iras engedely */
    IWDG_PR = 6;                            /* /256 */
    IWDG_RLR = 4095;                        /* ~26 s @ 40 kHz */
    for (uint32_t i = 0; i < 200000u && IWDG_SR; i++) { }   /* PVU/RVU frissules */
    IWDG_KR = 0xAAAA;
}

void wdg_kick(void) { IWDG_KR = 0xAAAA; }
