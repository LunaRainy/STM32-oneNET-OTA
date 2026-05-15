#include "stm32f10x.h"
#include "bsp_delay.h"
#include "bsp_oled.h"
#include "bsp_key.h"
#include "bsp_usart.h"
#include "esp8266.h"
#include "ota_tcp.h"
#include "bsp_spi_flash.h"

#define OTA_APP_ADDR 0x08002000
uint8_t Alarm_flag = 1;
void EnterOTAMode(void)
{
    OLED_Clear();
    OLED_ShowCH(0,0,(char*)"Entering OTA");

    ESP8266_Clear();

    SPI_FLASH_Init();  /* 初始化 SPI Flash，否则写入会卡死 */
    OTA_TCP_StartServer();

    while(1)
    {
        OTA_TCP_Process();
    }
}

/* 长按按键进入OTA */
uint8_t CheckOTAKey(void)
{
    if(GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_11) == 0)
    {
        DelayXms(2000);
        if(GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_11) == 0)
            return 1;
    }
    return 0;
}

int main(void)
{
    /* 重定向中断向量表 */
    SCB->VTOR = OTA_APP_ADDR;

    Delay_Init();
    OLED_Init();
    Key_Init();
    Usart_Init();

    OLED_ShowCH(0,0,(char*)"OTA v1.0");

    while(1)
    {
        if(CheckOTAKey())
        {
            EnterOTAMode();
        }
    }
}