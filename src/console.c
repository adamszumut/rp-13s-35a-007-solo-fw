/* console.c — UART-konzol (lasd console.h). */
#include "console.h"
#include "sys.h"
#include "bq.h"
#include "bqparam.h"
#include "config.h"
#include "fault.h"
#include "chg.h"
#include "soc.h"
#include "log.h"
#include "q15.h"
#include "ui.h"
#include "pwr.h"

static int s_hi_cnt = 0, s_lo_cnt = 0;
static int s_stream = 1;
static int s_ack = 0;
static const char *s_sleep_txt = "";
int  con_ack_take(void) { int a = s_ack; s_ack = 0; return a; }
void con_sleep_text(const char *t) { s_sleep_txt = t; }

static void put_i(long v) { if (v < 0) { uart_putc('-'); v = -v; } uart_u32((uint32_t)v); }
static void nl(void) { uart_puts("\r\n"); }

static void help(void) {
    uart_puts("bms_custom " FW_VERSION ": h help | s status | p parameters | l dump log | c status line on/off\r\n"
              "  B balancing seconds per cell | W/w long rest balancing start/stop | q acknowledge faults\r\n");
}

void con_tick_1s(void) {
    int hi = uart_rx_line_high();
    if (!uart_on()) {
        s_hi_cnt = hi ? s_hi_cnt + 1 : 0;
        if (s_hi_cnt >= 2) {                         /* adapter rakotve */
            uart_enable(1); s_lo_cnt = 0;
            uart_puts("\r\n=== bms_custom UART (adapter detected) ===\r\n");
            help();
        }
    } else {
        s_lo_cnt = hi ? 0 : s_lo_cnt + 1;
        if (s_lo_cnt >= 3) { uart_enable(0); s_hi_cnt = 0; }   /* adapter levetve */
    }
}

int con_stream(void) { return uart_on() && s_stream; }

static const char *state_name(int s) {
    switch (s) { case CS_CHARGING: return "CHARGING"; case CS_TOPBAL: return "TOPBAL";
                 case CS_FULL: return "FULL"; default: return "IDLE"; }
}

void con_status_line(void) {
    if (!uart_on()) return;
    long pk = bq_pack_mv(), cu = bq_current_ma();
    int tok = 0, t = therm_max_centiC(&tok);
    int fs = bq_fet_state();
    uart_puts("V="); put_i(pk);
    uart_puts(" I="); put_i(cu);
    uart_puts(" SOC="); put_i(soc_fused());
    uart_puts(" SOCv="); put_i(soc_percent(pk));
    uart_puts(" Q="); put_i(soc_q_mah()); uart_putc('/'); put_i((long)soc_cap_mah());
    uart_puts(" Tmax="); if (tok) put_i(t); else uart_puts("--");
    uart_puts(" E="); put_i(fault_code(chg_lowcut()));
    uart_puts(" DSG="); uart_putc((fs & BQ_FET_DSG) ? '1' : '0');
    uart_puts(" CHG="); uart_putc((fs & BQ_FET_CHG) ? '1' : '0');
    uart_puts(" chg="); uart_puts(state_name(chg_state()));
    uart_puts(chg_discharging() ? " DISCHARGING" : "");
    uart_puts(" Q15="); uart_putc(q15_is_on() ? '1' : '0');
    uart_puts(" bal="); uart_hex32(chg_bal_mask());
    uart_puts(" MOD="); uart_putc(ui_module_present() ? '1' : '0');
    uart_puts(" rest="); put_i((long)chg_rest_s());
    if (chg_rest_balancing()) uart_puts(" RBAL");
    if (chg_lb_mode()) uart_puts(chg_lb_mode() == LB_AUTO ? " LBAL=AUTO" : " LBAL=MANUAL");
    if (chg_cb_active()) uart_puts(" CBAL");
    nl();
}

static void status(void) {
    con_status_line();
    uart_puts("cells mV:");
    for (int i = 0; i < 13; i++) { uart_putc(' '); put_i(bq_cell_mv(i)); }
    nl();
    for (int i = 0; i < 3; i++) {
        int ok = 0, t = therm_ts_centiC(i, &ok);
        uart_puts("TS"); uart_u32((uint32_t)i + 1); uart_puts("=");
        if (ok) put_i(t); else uart_puts("--");
        uart_puts(" ");
    }
    uart_puts("(0.01 C)  ff="); uart_hex32(fault_flags());
    uart_puts(" SYS_STAT="); uart_hex32(bq_sys_stat());
    uart_puts(" OCD~"); put_i(bq_ocd_ma_actual()); uart_puts(" SCD~"); put_i(bq_scd_ma_actual());
    nl();
}

static void params(void) {
    const bqp_t *b = bqp_get();
    uart_puts("bq-param (SPI-flash 0x000000):"); nl();
    uart_puts("  cell_ov_mv=");  uart_u32(b->cell_ov_mv);  uart_puts(" ov_delay_s="); uart_u32(b->ov_delay_s); nl();
    uart_puts("  cell_uv_mv=");  uart_u32(b->cell_uv_mv);  uart_puts(" uv_delay_s="); uart_u32(b->uv_delay_s); nl();
    uart_puts("  ocd_ma=");      uart_u32(b->ocd_ma);      uart_puts(" scd_ma=");     uart_u32(b->scd_ma);     nl();
    uart_puts("  chg_oc_ma=");   uart_u32(b->chg_oc_ma);   uart_puts(" chg_end_ma="); uart_u32(b->chg_end_ma); nl();
    uart_puts("  bal_enable=");  uart_u32(b->bal_enable);  uart_puts(" bal_min_mv="); uart_u32(b->bal_min_mv);
    uart_puts(" bal_delta_mv="); uart_u32(b->bal_delta_mv); nl();
    uart_puts("  dsg_cut_soc="); uart_u32(b->dsg_cut_soc);
    uart_puts(" bal_on_s="); uart_u32(b->bal_on_s); uart_puts(" bal_off_s="); uart_u32(b->bal_off_s); nl();
    uart_puts("  chg_max_mv="); uart_u32(b->chg_max_mv); uart_puts(" dsg_min_mv="); uart_u32(b->dsg_min_mv);
    uart_puts("  (FW limits with headroom; bq HW limits: OV/UV above)"); nl();
    uart_puts("  learned capacity (SPI-flash 0x000800): ");
    if (bqp_cap_get()) { uart_u32(bqp_cap_get()); uart_puts(" mAh"); } else uart_puts("none");
    uart_puts(", in use: "); uart_u32(soc_cap_mah());
    uart_puts(soc_cap_from_flash() ? " mAh (saved)" : " mAh (cap_mah default / learning)"); nl();
    uart_puts("sleep: "); uart_puts(s_sleep_txt); uart_puts(", slept "); uart_u32(sys_slept_s()); uart_puts(" s since boot"); nl();
    uart_puts(cfg_from_defaults() ? "config (internal flash): DEFAULT" : "config (internal flash): FLASH"); nl();
    for (int i = 0; i < P_COUNT; i++) { uart_puts("  "); uart_puts(cfg_name(i)); uart_puts("="); uart_u32(cfg_get(i)); nl(); }
}

static int16_t rd16(const uint8_t *p) { return (int16_t)(p[0] | (p[1] << 8)); }
static int32_t rd32(const uint8_t *p) { return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24)); }

/* ertek-rekord (tag + int32) olvashato alakban: "IMB=cell=7,mV=12", "CAP=mAh=14820", "RBL+mV=34" */
static void put_value(const char *tag, int32_t v) {
    for (int i = 0; i < 4; i++) uart_putc(tag[i]);
    if (tag[0] == 'C' && tag[1] == 'A') { uart_puts("mAh="); put_i(v); }              /* CAP= */
    else if ((tag[0] == 'I' && tag[1] == 'M') || (tag[0] == 'D' && tag[1] == 'R') ||
             (tag[0] == 'S' && tag[1] == 'A')) {                                      /* cella<<16|mV */
        uart_puts("cell="); put_i(((uint32_t)v >> 16) + 1); uart_puts(",mV="); put_i(v & 0xFFFF);
    } else if (tag[0] == 'D' && tag[1] == 'T') {                                       /* DTC= */
        uart_puts("TS"); put_i(((uint32_t)v >> 16) + 1); uart_puts(",rise_cC="); put_i(v & 0xFFFF);
    } else { uart_puts("mV="); put_i(v); }                                            /* RBL+/RBL-/TOP= */
}

/* Ertek-esemeny azonnali kiirasa a konzolra (alvas kozben is, az RTC-ebresztesbol), ha az
 * adapter rajta van; utana a cellak. Pl.: "# RBL+mV=34  cells mV: 3964 ... 4096" */
void con_value_event(const char *tag4, int32_t v) {
    if (!uart_on()) return;
    uart_puts("# "); put_value(tag4, v);
    uart_puts("  cells mV:");
    for (int i = 0; i < 13; i++) { uart_putc(' '); put_i(bq_cell_mv(i)); }
    nl();
}

/* naplo-rekord kiirasa; a TIPUST a HOSSZ azonositja (39 B pillanatkep, 4 B esemeny) */
static int dump_cb(void *ctx, uint32_t seq, uint32_t ts, const uint8_t *p, uint8_t len, int ok) {
    (void)ctx;
    if (uart_rx_ready()) { uart_getc_nb(); uart_puts("-- aborted --\r\n"); return 1; }
    uart_u32(seq); uart_putc(','); uart_u32(ts); uart_putc(',');
    if (!ok) uart_puts("CSUM!,");
    if (len == 4) {
        uart_puts("EV,"); for (int i = 0; i < 4; i++) uart_putc((char)p[i]);
    } else if (len == 8) {                       /* ertek-rekord: tag + int32 */
        uart_puts("VAL,");
        put_value((const char *)p, rd32(p + 4));
    } else if (len == 39) {
        uart_puts("SNAP,V="); put_i(rd32(p)); uart_puts(",I="); put_i(rd32(p + 4)); uart_puts(",c=");
        for (int i = 0; i < 13; i++) { if (i) uart_putc('/'); put_i(rd16(p + 8 + 2 * i)); }
        uart_puts(",SOC="); put_i((int8_t)p[34]);
        uart_puts(",T="); put_i(rd16(p + 35));
        uart_puts(",lvl="); uart_u32(p[37]); uart_puts(",stat="); uart_hex8(p[38]);
    } else {
        uart_puts("RAW,"); for (int i = 0; i < len; i++) uart_hex8(p[i]);
    }
    nl();
    return 0;
}

static void dump_log(void) {
    uart_puts("# log: seq,ts(s since boot, incl. sleep),type,data  (any key: stop)\r\n");
    uint32_t n = log_iter(dump_cb, 0);
    uart_puts("# records: "); uart_u32(n); nl();
}

/* balanszolt masodpercek cellankent + a feltoltes-szamlalo */
static void bal_print(void) {
    uart_puts("balance s since boot (C1..C13):");
    for (int i = 0; i < 13; i++) { uart_putc(' '); uart_u32(chg_bal_sec(i)); }
    uart_puts("\r\nfull charges since flashing: "); uart_u32((uint32_t)chg_lb_count());
    uart_puts(chg_lb_count() >= 10 ? " (long balancing: manual only)" : " (long balancing after 1, 2, 5, 10)");
    nl();
}

void con_poll(void) {
    int c = uart_getc_nb();
    if (c < 0) return;
    switch (c) {
        case 'h': case '?': help(); break;
        case 's': status(); break;
        case 'p': params(); break;
        case 'l': dump_log(); break;
        case 'c': s_stream = !s_stream; break;
        case 'B': bal_print(); break;
        case 'W': chg_lb_manual(1); uart_puts("long balancing: ON (manual)\r\n"); break;
        case 'w': chg_lb_manual(0); uart_puts("long balancing: OFF\r\n"); break;
        case 'q': s_ack = 1; break;
        default: break;
    }
}
