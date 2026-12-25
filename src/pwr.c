/* pwr.c — power-manager + Stop mod (EXTI + RTC/LSI) a bms_custom-hoz. */
#include "regs.h"
#include "pwr.h"
#include "sys.h"

/* --- a regs.h-ban nem szereplo perifeeriak (csak itt kellenek) --- */
#define PWR_BASE     0x40007000u
#define PWR_CR       REG32(PWR_BASE + 0x00)
#define PWR_CR_LPDS  (1u << 0)
#define PWR_CR_PDDS  (1u << 1)
#define PWR_CR_CWUF  (1u << 2)
#define PWR_CR_DBP   (1u << 8)
#define RCC_APB1_PWREN (1u << 28)

#define SYSCFG_BASE  0x40010000u
#define SYSCFG_EXTICR1 REG32(SYSCFG_BASE + 0x08)
#define SYSCFG_EXTICR4 REG32(SYSCFG_BASE + 0x14)
#define RCC_APB2_SYSCFGEN (1u << 0)

#define EXTI_BASE    0x40010400u
#define EXTI_IMR     REG32(EXTI_BASE + 0x00)
#define EXTI_RTSR    REG32(EXTI_BASE + 0x08)
#define EXTI_FTSR    REG32(EXTI_BASE + 0x0C)
#define EXTI_PR      REG32(EXTI_BASE + 0x14)

#define SCB_SCR      REG32(0xE000ED10u)
#define SCR_SLEEPDEEP (1u << 2)
#define SCB_ICSR     REG32(0xE000ED04u)
#define ICSR_PENDSTCLR (1u << 25)
#define NVIC_ISER    REG32(0xE000E100u)
#define NVIC_ICPR    REG32(0xE000E280u)
#define IRQ_RTC      2
#define IRQ_EXTI0_1  5
#define IRQ_EXTI4_15 7

#define RCC_CSR      REG32(RCC_BASE + 0x24)   /* F0: 0x24 (a korabbi 0x54 hibas volt -> LSIRDY-varas orokre) */
#define RCC_CSR_LSION  (1u << 0)
#define RCC_CSR_LSIRDY (1u << 1)
#define RCC_BDCR     REG32(RCC_BASE + 0x20)
#define BDCR_RTCSEL_LSI (2u << 8)
#define BDCR_RTCEN   (1u << 15)

#define RTC_BASE     0x40002800u
#define RTC_CR       REG32(RTC_BASE + 0x08)
#define RTC_ISR      REG32(RTC_BASE + 0x0C)
#define RTC_PRER     REG32(RTC_BASE + 0x10)
#define RTC_WUTR     REG32(RTC_BASE + 0x14)
#define RTC_WPR      REG32(RTC_BASE + 0x24)
#define RTC_CR_WUTE  (1u << 10)
#define RTC_CR_WUTIE (1u << 14)
#define RTC_ISR_WUTWF (1u << 2)
#define RTC_ISR_RSF   (1u << 5)
#define RTC_ISR_INITF (1u << 6)
#define RTC_ISR_INIT  (1u << 7)
#define RTC_ISR_WUTF  (1u << 10)
#define RTC_EXTI_LINE (1u << 20)

#define BIT1   (1u << 1)
#define BIT14  (1u << 14)
#define BIT15  (1u << 15)

/* az EXTI/RTC ISR-ek ide gyujtik az ebresztesi okot */
volatile uint32_t g_pwr_wake = 0;

/* PC14 (5V-rail) allapot-tukor. A kijelzo ES a status-RGB-LED-ek errol a 5V-rolrol
 * mennek (user, 2026-12-21) -> a disp.c / sys.c ebbol tudja, szabad-e hajtani oket.
 * Alap: 0 (KI), mert a BSS nullazott es pwr_init() is kikapcsolva inditja a railt. */
static int g_rail = 0;

/* PB15 (touch_pw) allapot-tukor; alap: 0 (KI). */
static int g_touch_pw = 0;

static void pull(uint32_t port, int pin, uint32_t m) {     /* 0 = nincs, 1 = fel, 2 = le */
    GPIO_PUPDR(port) = (GPIO_PUPDR(port) & ~(3u << (pin * 2))) | (m << (pin * 2));
}

void pwr_init(void) {
    RCC_AHBENR |= RCC_IOPAEN | RCC_IOPBEN | RCC_IOPCEN | RCC_IOPFEN;

    /* PB2 = meres-engedely (P+/toltoport osztok + 3 NTC tapja, docs/04): vegig KI, igy nem folyik
     * rajtuk aram. A merest a bms_custom_debug tudja (`A`), itt nincs ADC. */
    gpio_set(GPIOB_BASE, 2, 0);
    gpio_mode(GPIOB_BASE, 2, 1);

    /* Nem hasznalt, reszben lebego labak: analog mod (a lebego digitalis bemenet aramot vesz fel).
     * PA0/PA4/PA5 NTC, PA1/PA7 osztok, PA3 gyorsulasmero INT, PA6 bekotetlen, PC13 Q10. */
    {
        static const uint8_t an[] = { 0, 1, 3, 4, 5, 6, 7 };
        for (unsigned i = 0; i < sizeof an; i++) { pull(GPIOA_BASE, an[i], 0); gpio_mode(GPIOA_BASE, an[i], 3); }
        gpio_mode(GPIOC_BASE, 13, 3);
    }
    /* PF0 = masodlagos cellavedelem tilto vonala: CSAK bemenet (R113-on at a tiltast hajtana) */
    gpio_mode(GPIOF_BASE, 0, 0); pull(GPIOF_BASE, 0, 0);

    /* PC14 = 5V buck + CAN-izolator engedely; kimenet, alap: KI */
    gpio_mode(GPIOC_BASE, 14, 1);
    gpio_set(GPIOC_BASE, 14, 0);
    g_rail = 0;

    /* Ebreszto-bemenetek */
    gpio_mode(GPIOB_BASE, 1, 0);  pull(GPIOB_BASE, 1, 0);   /* PB1 tolto (OK2), R143 lehuzza */
    pull(GPIOB_BASE, 9, 0);  gpio_mode(GPIOB_BASE, 9, 3);   /* PB9 CAN-jel (OK1): nem hasznalt, lebegne -> analog */
    gpio_mode(GPIOC_BASE, 15, 0);   /* PC15 Load_DEC, active-low */
    gpio_mode(GPIOB_BASE, 14, 0);   /* PB14 touch, active-low */

    /* active-low bemenetek -> pull-up (01) */
    GPIO_PUPDR(GPIOC_BASE) = (GPIO_PUPDR(GPIOC_BASE) & ~(3u << (15 * 2))) | (1u << (15 * 2));
    GPIO_PUPDR(GPIOB_BASE) = (GPIO_PUPDR(GPIOB_BASE) & ~(3u << (14 * 2))) | (1u << (14 * 2));

    /* PB15 = "touch_pw" (a lecsiszolt touch-IC tap/engedely, user 2026-12-21) ->
     * kimenet, alap: KI. Hipotezis: a touch-IC csak PB15=HIGH mellett tapolt, ezert
     * PB14 (a kimenete) addig lebeg. Lasd pwr_touch_pw(). */
    gpio_mode(GPIOB_BASE, 15, 1);
    gpio_set(GPIOB_BASE, 15, 0);
    g_touch_pw = 0;
}

void pwr_rail(int on) { g_rail = on ? 1 : 0; gpio_set(GPIOC_BASE, 14, g_rail); }
int  pwr_rail_on(void) { return g_rail; }

void pwr_touch_pw(int on) { g_touch_pw = on ? 1 : 0; gpio_set(GPIOB_BASE, 15, on ? 1 : 0); }
int  pwr_touch_pw_on(void) { return g_touch_pw; }

/* --- kijelzo-modul jelenlet: PB14 pull-csere proba (lasd pwr.h) ---
 * A touch-IC kimenete (a modulon) uresjaratban HIGH-ra hajtja/huzza a PB14-et. Ha a modul
 * nincs bedugva, a lab LEBEG: belso pull-down-nal 0, pull-up-pal 1. A proba alatt az
 * EXTI14 maszkolva (a pull-csere ne okozzon hamis touch-ebresztest), utana pull-up vissza. */
static void p_delay(volatile uint32_t n) { while (n--) __asm__ volatile("nop"); }
#define PB14_PUPD_SHIFT (14 * 2)
static void pb14_pull(uint32_t pupd) {
    GPIO_PUPDR(GPIOB_BASE) = (GPIO_PUPDR(GPIOB_BASE) & ~(3u << PB14_PUPD_SHIFT)) | (pupd << PB14_PUPD_SHIFT);
}
int pwr_touch_probe(void) {
    uint32_t imr = EXTI_IMR;
    EXTI_IMR = imr & ~BIT14;
    pb14_pull(2u);                   /* pull-down */
    p_delay(400);                    /* ~200 us @8 MHz: a kabel-kapacitas atfeltoltodik */
    int lo = gpio_get(GPIOB_BASE, 14);
    pb14_pull(1u);                   /* pull-up (az alap) */
    p_delay(400);
    int hi = gpio_get(GPIOB_BASE, 14);
    EXTI_PR  = BIT14;                /* a proba okozta fuggo el torlese */
    EXTI_IMR = imr;
    return (lo ? PWR_TP_LVL_PD : 0) | (hi ? PWR_TP_LVL_PU : 0);
}

int pwr_load_demand(void)    { return !gpio_get(GPIOC_BASE, 15); } /* active-low */
int pwr_touch(void)          { return !gpio_get(GPIOB_BASE, 14); } /* active-low */

/* --- EXTI vonalak bekotese a megfelelo portokra + elek --- */
static void exti_arm(void) {
    RCC_APB2ENR |= RCC_APB2_SYSCFGEN;

    /* EXTI1 -> PB (EXTICR1 [7:4]), EXTI14 -> PB (EXTICR4 [11:8]), EXTI15 -> PC (EXTICR4 [15:12]) */
    SYSCFG_EXTICR1 = (SYSCFG_EXTICR1 & ~(0xFu << 4)) | (0x1u << 4);          /* PB1 */
    SYSCFG_EXTICR4 = (SYSCFG_EXTICR4 & ~((0xFu << 8) | (0xFu << 12)))
                   | (0x1u << 8)    /* PB14 */
                   | (0x2u << 12);  /* PC15 */

    EXTI_RTSR |= BIT1;              /* PB1 tolto radugasa: felfuto el */
    EXTI_FTSR |= BIT14 | BIT15;     /* touch + merites: lefuto el (active-low) */
    EXTI_IMR  |= BIT1 | BIT14 | BIT15;
    EXTI_PR    = BIT1 | BIT14 | BIT15;   /* fuggo bitek torlese (write-1-clear) */

    NVIC_ICPR = (1u << IRQ_EXTI0_1) | (1u << IRQ_EXTI4_15);
    NVIC_ISER = (1u << IRQ_EXTI0_1) | (1u << IRQ_EXTI4_15);
}

/* --- RTC(LSI) periodikus wakeup rtc_s masodpercenkent --- */
#define RTC_TMO 400000u        /* korlatos varakozasok (~0,3 s @8 MHz) — sose ragadjon be */
static int rtc_arm(uint32_t rtc_s) {
    if (rtc_s == 0) return 0;
    uint32_t n;

    RCC_APB1ENR |= RCC_APB1_PWREN;
    PWR_CR |= PWR_CR_DBP;                        /* backup-domain iras engedely */

    RCC_CSR |= RCC_CSR_LSION;
    for (n = 0; n < RTC_TMO && !(RCC_CSR & RCC_CSR_LSIRDY); n++) { }
    if (n >= RTC_TMO) return -1;

    if (!(RCC_BDCR & BDCR_RTCEN)) {
        RCC_BDCR |= BDCR_RTCSEL_LSI | BDCR_RTCEN;
    }

    RTC_WPR = 0xCA; RTC_WPR = 0x53;              /* write-protect feloldas */

    /* INIT: prescalerek ~1 Hz ck_spre-hez (LSI ~40 kHz: 40000/125/320 = 1.0 Hz) */
    RTC_ISR |= RTC_ISR_INIT;
    for (n = 0; n < RTC_TMO && !(RTC_ISR & RTC_ISR_INITF); n++) { }
    if (n >= RTC_TMO) { RTC_ISR &= ~RTC_ISR_INIT; RTC_WPR = 0xFF; return -1; }
    RTC_PRER = (124u << 16) | 319u;              /* async=124, sync=319 */
    RTC_ISR &= ~RTC_ISR_INIT;

    /* wakeup-timer: ck_spre (1 Hz), WUTR = sec-1 */
    RTC_CR &= ~RTC_CR_WUTE;
    for (n = 0; n < RTC_TMO && !(RTC_ISR & RTC_ISR_WUTWF); n++) { }
    if (n >= RTC_TMO) { RTC_WPR = 0xFF; return -1; }
    RTC_CR = (RTC_CR & ~0x7u) | 0x4u;            /* WUCKSEL = 100b = ck_spre */
    RTC_WUTR = (rtc_s - 1u) & 0xFFFFu;
    RTC_ISR &= ~RTC_ISR_WUTF;                    /* fuggo flag torlese */
    RTC_CR |= RTC_CR_WUTIE | RTC_CR_WUTE;

    RTC_WPR = 0xFF;                              /* write-protect vissza */

    EXTI_RTSR |= RTC_EXTI_LINE;
    EXTI_IMR  |= RTC_EXTI_LINE;
    EXTI_PR    = RTC_EXTI_LINE;

    NVIC_ICPR = (1u << IRQ_RTC);
    NVIC_ISER = (1u << IRQ_RTC);
    return 0;
}

static int s_rtc_fail = 0;
int pwr_rtc_failed(void) { return s_rtc_fail; }

int pwr_rtc_test(uint32_t rtc_s) {
    g_pwr_wake = 0;
    exti_arm();
    if (rtc_arm(rtc_s) != 0) return -1;
    uint32_t t0 = millis();
    while (!(g_pwr_wake & PWR_WAKE_RTC) && (millis() - t0) < rtc_s * 1000u + 3000u) __asm__ volatile("wfi");
    return (int)g_pwr_wake;
}

uint32_t pwr_stop(uint32_t rtc_s) {
    g_pwr_wake = 0;

    exti_arm();
    if (rtc_arm(rtc_s) != 0) {
        /* RTC nem indult: NEM megyunk STOP-ba (a watchdog ott ujraindítana), hanem konnyu
         * alvas (WFI, a SysTick 1 ms-onkent ebreszt) rtc_s mp-ig vagy EXTI-ig — a hivo
         * szamara ugyanaz a viselkedes, csak tobb fogyasztassal. */
        s_rtc_fail = 1;
        uint32_t t0 = millis();
        while (!g_pwr_wake && (millis() - t0) < rtc_s * 1000u) __asm__ volatile("wfi");
        if (!g_pwr_wake) g_pwr_wake = PWR_WAKE_RTC;
        return g_pwr_wake;
    }

    /* Stop mod: SLEEPDEEP + PDDS=0 (Stop, nem Standby) + LPDS=1 (low-power reg) */
    RCC_APB1ENR |= RCC_APB1_PWREN;
    PWR_CR |= PWR_CR_CWUF;
    PWR_CR = (PWR_CR & ~PWR_CR_PDDS) | PWR_CR_LPDS;
    SCB_SCR |= SCR_SLEEPDEEP;

    /* SysTick-megszakitas KI: egy epp fuggo tick ne ebresszen azonnal (a hivo 10 s alvast konyvelne).
     * A WFI tiltott megszakitasok mellett is felebred a fuggo IRQ-ra, ezert az ellenorzes es a WFI
     * kozott erkezo el sem veszhet el (kulonben csak az RTC ebresztene). */
    STK_CTRL &= ~STK_TICKINT;
    SCB_ICSR  = ICSR_PENDSTCLR;
    while (!g_pwr_wake) {
        __asm__ volatile("cpsid i" ::: "memory");
        if (!g_pwr_wake) __asm__ volatile("dsb\n wfi");
        __asm__ volatile("cpsie i\n isb" ::: "memory");   /* itt fut le az ISR */
    }
    STK_CTRL |= STK_TICKINT;

    /* --- ebredes: HSI 8 MHz-rol indul ujra (F0 Stop-exit alapertelmezes) --- */
    SCB_SCR &= ~SCR_SLEEPDEEP;

    return g_pwr_wake;
}

/* ====== megszakitas-kiszolgalok (a startup.c vektortablabol) ====== */
/* Kozos kiszolgalo az osszes vonalra: igy barmelyik vektoron jon is, a fuggo bit torlodik
 * (nem torolt bit = vegtelen megszakitas). */
static void exti_service(void) {
    uint32_t pr = EXTI_PR & (BIT1 | BIT14 | BIT15);
    /* tolto: az elso el utan maszkolva (ebren minden erintkezo-perges IRQ lenne);
     * a kovetkezo elalvaskor az exti_arm() elesiti ujra */
    if (pr & BIT1)  g_pwr_wake |= PWR_WAKE_CHARGE;
    EXTI_IMR &= ~(pr & BIT1);
    if (pr & BIT14) g_pwr_wake |= PWR_WAKE_TOUCH;
    if (pr & BIT15) g_pwr_wake |= PWR_WAKE_LOAD;
    EXTI_PR = pr;                                /* write-1-clear */
}
void EXTI0_1_IRQHandler(void)  { exti_service(); }
void EXTI4_15_IRQHandler(void) { exti_service(); }

void RTC_IRQHandler(void) {
    RTC_WPR = 0xCA; RTC_WPR = 0x53;
    RTC_ISR &= ~RTC_ISR_WUTF;
    RTC_WPR = 0xFF;
    EXTI_PR = RTC_EXTI_LINE;
    g_pwr_wake |= PWR_WAKE_RTC;
}
