/* Minimal GCC startup for the medium-density STM32F103. The Keil targets
 * continue to use the original vendor startup file. */
#include <stdint.h>
extern uint32_t _estack, _sidata, _sdata, _edata, _sbss, _ebss;
extern void SystemInit(void);
extern int main(void);

void Reset_Handler(void)
{
    uint32_t *from = &_sidata;
    for (uint32_t *p = &_sdata; p < &_edata; ++p) *p = *from++;
    for (uint32_t *p = &_sbss; p < &_ebss; ++p) *p = 0;
    SystemInit();
    main();
    for (;;) { }
}

void trap(void) { for (;;) { } }
#define WEAK(name) void name(void) __attribute__((weak, alias("trap")))
WEAK(SysTick_Handler);
WEAK(USART1_IRQHandler);
WEAK(USART2_IRQHandler);
WEAK(HardFault_Handler);

typedef void (*Handler)(void);
__attribute__((used, section(".vectors")))
const Handler vectors[59] = {
    (Handler)&_estack, Reset_Handler, trap, HardFault_Handler,
    trap, trap, trap, 0, 0, 0, 0, trap, trap, 0, trap, SysTick_Handler,
    [16 ... 52] = trap,
    [53] = USART1_IRQHandler, [54] = USART2_IRQHandler,
    [55 ... 58] = trap
};
