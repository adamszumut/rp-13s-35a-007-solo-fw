/* q15.c — a tolto-ag Q15 FET-jenek aramfuggo bekapcsolasa (PA8). Lasd q15.h. */
#include "q15.h"
#include "regs.h"
#include "bq.h"      /* BQ_CHG_SIGN */

static int s_on = 0;
static int s_cnt = 0;

static void pa8(int hi) { gpio_set(GPIOA_BASE, 8, hi ? 1 : 0); }

void q15_init(void) { pa8(0); gpio_mode(GPIOA_BASE, 8, 1); s_on = 0; s_cnt = 0; }

void q15_off(void) { pa8(0); s_on = 0; s_cnt = 0; }

void q15_tick(int chg_allowed, long i_ma) {
    long ichg = (long)BQ_CHG_SIGN * i_ma;          /* + = toltes */
    if (!chg_allowed || ichg < Q15_OFF_MA) { q15_off(); return; }
    if (s_on) return;                              /* BE marad, amig OFF fole van */
    if (ichg >= Q15_ON_MA) {
        if (++s_cnt >= Q15_ON_N) { pa8(1); s_on = 1; }
    } else {
        s_cnt = 0;                                 /* OFF..ON kozott: KI marad, var */
    }
}

int q15_is_on(void) { return s_on; }
