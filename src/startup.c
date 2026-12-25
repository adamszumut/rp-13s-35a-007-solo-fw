/* Minimal startup for STM32F072CB (Cortex-M0) — nincs HAL, nincs libc.
 * Vektortabla + Reset_Handler (.data masolas, .bss nullazas, main hivas).
 * SysTick -> sys.c; EXTI0_1 + EXTI4_15 + RTC -> pwr.c (alvo mod ebresztoi). */

#include <stdint.h>

extern uint32_t _estack;
extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss;

int  main(void);
void Reset_Handler(void);
void SysTick_Handler(void);          /* sys.c */
void EXTI0_1_IRQHandler(void);       /* pwr.c (IRQ 5) */
void EXTI4_15_IRQHandler(void);      /* pwr.c (IRQ 7) */
void RTC_IRQHandler(void);           /* pwr.c (IRQ 2) */
void Default_Handler(void) { while (1) { } }
/* Processzorhiba: azonnali ujrainditas, nem ~26 s mulva a watchdog. A bq a FET-allapotot es a
 * hardveres vedelmet kozben is tartja. */
void HardFault_Handler(void) {
    *(volatile uint32_t *)0xE000ED0Cu = 0x05FA0004u;   /* AIRCR: SYSRESETREQ */
    while (1) { }
}

/* A [16..47]=Default_Handler tartomany utan harom IRQ-t felulirunk (RTC, EXTI0_1, EXTI4_15);
 * ez szandekos -> az -Woverride-init figyelmeztetest itt elnemitjuk. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Woverride-init"
__attribute__((section(".isr_vector"), used))
void (*const g_vectors[16 + 32])(void) = {
    (void (*)(void))(&_estack), /* 0: initial SP            */
    Reset_Handler,              /* 1: Reset                 */
    Default_Handler,            /* 2: NMI                   */
    HardFault_Handler,          /* 3: HardFault             */
    0, 0, 0, 0, 0, 0, 0,        /* 4..10 reserved           */
    Default_Handler,            /* 11: SVC                  */
    0, 0,                       /* 12,13 reserved           */
    Default_Handler,            /* 14: PendSV               */
    SysTick_Handler,            /* 15: SysTick (1 ms)       */
    /* 16..47: IRQ-k */
    [16 ... 47]   = Default_Handler,
    [16 + 2]      = RTC_IRQHandler,        /* IRQ2  = RTC (wakeup-timer)  */
    [16 + 5]      = EXTI0_1_IRQHandler,    /* IRQ5  = EXTI vonalak 0..1   */
    [16 + 7]      = EXTI4_15_IRQHandler,   /* IRQ7  = EXTI vonalak 4..15  */
};
#pragma GCC diagnostic pop

void Reset_Handler(void)
{
    uint32_t *src = &_sidata;
    for (uint32_t *dst = &_sdata; dst < &_edata; ) *dst++ = *src++;
    for (uint32_t *dst = &_sbss;  dst < &_ebss;  ) *dst++ = 0;
    main();
    while (1) { }
}
