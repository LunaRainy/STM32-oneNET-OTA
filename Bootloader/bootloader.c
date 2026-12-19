#include "stm32f10x.h"
#include "ota.h"

/* No C epilogue or stack access after changing MSP. */
#if defined(__CC_ARM)
__asm void handoff(uint32_t sp_value, uint32_t pc_value)
{
    MSR MSP, r0
    CPSIE i
    BX r1
}
#else
__attribute__((naked, noreturn)) static void handoff(uint32_t sp_value, uint32_t pc_value)
{
    __asm volatile ("msr msp, r0\n cpsie i\n bx r1");
}
#endif

static void arm_trial_watchdog(void)
{
    /* Software-start IWDG. A hung trial eventually resets even before main. */
    IWDG->KR = 0xcccc;
    IWDG->KR = 0x5555;
    IWDG->PR = 6;         /* LSI / 256 */
    IWDG->RLR = 4095;
    while (IWDG->SR) { }  /* already under watchdog supervision */
    IWDG->KR = 0xaaaa;
}

int main(void)
{
    BootAction action = ota_boot();
    if (action == BOOT_STOP) {
        /* No trustworthy image. Keep SWD available and expose a diagnostic. */
        RCC->APB2ENR |= RCC_APB2ENR_IOPCEN;
        GPIOC->CRH = (GPIOC->CRH & ~(15u << 20)) | (2u << 20);
        GPIOC->BRR = GPIO_Pin_13;
        for (;;) __WFI();
    }
    __disable_irq();
    SysTick->CTRL = 0;
    for (unsigned i = 0; i < 2; ++i) {
        NVIC->ICER[i] = 0xffffffffu;
        NVIC->ICPR[i] = 0xffffffffu;
    }
    if (action == BOOT_TRIAL) arm_trial_watchdog();
    SCB->VTOR = APP_BASE;
    __DSB();
    __ISB();
    handoff(*(const uint32_t *)APP_BASE, *(const uint32_t *)(APP_BASE + 4));
    for (;;) { }
}
