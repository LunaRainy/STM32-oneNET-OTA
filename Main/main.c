#include "stm32f10x.h"
#include "bsp_usart.h"
#include "bsp_oled.h"
#include "esp8266_ota.h"
#include "ota_tcp.h"
#include <stdio.h>

static int pressed(void) { return !(GPIOB->IDR & GPIO_Pin_11); }

void screen(unsigned row, const char *text)
{
    for (unsigned i = 0; i < 16; ++i) {
        uint8_t c = *text ? (uint8_t)*text++ : ' ';
        OLED_ShowChar((uint8_t)(8*i), (uint8_t)(2*row), c);
    }
}

/* Confirm only after seeing a release and a new debounced press. A wedged
 * application is covered by the bootloader's independent watchdog. */
static void trial_window(void)
{
    screen(1, "Trial: KEY3 OK");
    screen(2, "10s or rollback");
    UsartPrintf(USART_DEBUG, "TRIAL: press KEY3 within 10 seconds\r\n");
    uint32_t start = millis();
    unsigned released = 0, held = 0;
    while (millis()-start < 10000) {
        wait_ms(10);
        if (!pressed()) {
            held = 0;
            if (released < 5) ++released;
        } else if (released < 5) {
            released = 0;
        } else if (++held >= 5) {
            if (ota_confirm()) {
                screen(2, "Confirmed");
                UsartPrintf(USART_DEBUG, "CONFIRMED\r\n");
                wait_ms(300);
            }
            break;
        }
    }
    NVIC_SystemReset();
}

int main(void)
{
    SCB->VTOR = APP_BASE;
    SystemCoreClockUpdate();
    if (SysTick_Config(SystemCoreClock / 1000)) for (;;) { }
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);
    GPIO_InitTypeDef input = {GPIO_Pin_11, GPIO_Speed_2MHz, GPIO_Mode_IPU};
    GPIO_Init(GPIOB, &input);
    Usart_Init();
    OLED_Init();

    uint32_t version;
    int trial;
    if (!ota_running(&version, &trial)) {
        screen(0, "Image fault");
        for (;;) __WFI();
    }
    char label[17];
    snprintf(label, sizeof label, "Build %lu", (unsigned long)version);
    screen(0, label);
    UsartPrintf(USART_DEBUG, "%s\r\n", label);
    if (trial) trial_window();

    screen(1, "Confirmed");
    screen(2, "Hold KEY3 2s");
    /* A key held through reset must not open the server automatically. */
    while (pressed()) wait_ms(20);
    unsigned held = 0;
    while (held < 100) {
        wait_ms(20);
        held = pressed() ? held + 1 : 0;
    }
    OLED_Clear();
    OtaResult result = ota_session();
    at_close();
    OLED_Clear();
    if (result == OTA_OK) {
        screen(0, "Staged");
        screen(1, "Reboot to trial");
    } else {
        snprintf(label, sizeof label, "Rejected E%u", (unsigned)result);
        screen(0, label);
    }
    UsartPrintf(USART_DEBUG, "OTA result=%u\r\n", (unsigned)result);
    wait_ms(1200);
    NVIC_SystemReset();
    for (;;) { }
}
