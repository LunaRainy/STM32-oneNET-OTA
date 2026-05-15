/**
  ******************************************************************************
  * @file    bootloader.c
  * @author  OTA Team
  * @version V1.0
  * @date    2026-05-02
  * @brief   STM32F103C8T6 OTA Bootloader
  *          上电检测升级标志，若有则从 SPI Flash 读取固件到 APP 区，
  *          然后清除标志并跳转到 APP 执行。
  ******************************************************************************
**/

#include "stm32f10x.h"

/* STM32F103C8 每页大小为 1KB */
#define FLASH_PAGE_SIZE         1024

/* Flash 分区地址定义 */
#define OTA_APP_ADDR            0x08002000  /* APP 起始地址 */
#define OTA_APP_SIZE            0x0000B000  /* APP 大小 (44KB) */

#define OTA_SPI_TEMP_ADDR       0x00000000  /* SPI Flash 中 OTA 固件起始偏移 */
#define OTA_SPI_TEMP_SIZE       0x00010000  /* 预留 64KB */

#define OTA_FLAG_ADDR           0x0800F800  /* 升级标志位地址 */
#define OTA_FLAG_RUN_APP        0xAABBCCDD  /* 正常运行标志 */
#define OTA_UPDATE_FLAG_VALUE   0xAAAAAAAA  /* 需要升级的标志值 */

/* SPI Flash 引脚定义 */
#define SPI_FLASH_CS_PORT       GPIOB
#define SPI_FLASH_CS_PIN        GPIO_Pin_12
#define SPI_FLASH_CS_CLK        RCC_APB2Periph_GPIOB

#define SPI_FLASH_SPI           SPI2
#define SPI_FLASH_SPI_CLK       RCC_APB1Periph_SPI2

#define SPI_FLASH_SCK_PIN       GPIO_Pin_13
#define SPI_FLASH_MISO_PIN      GPIO_Pin_14
#define SPI_FLASH_MOSI_PIN      GPIO_Pin_15

#define SPI_FLASH_CS_LOW()      GPIO_ResetBits(SPI_FLASH_CS_PORT, SPI_FLASH_CS_PIN)
#define SPI_FLASH_CS_HIGH()     GPIO_SetBits(SPI_FLASH_CS_PORT, SPI_FLASH_CS_PIN)

/* W25Qxx 指令 */
#define W25X_ReadData           0x03
#define W25X_ReadStatusReg      0x05
#define WIP_Flag                0x01
#define SPI_FLASH_PAGE_SIZE     256

/* 函数声明 */
static void Bootloader_JumpToApp(void);
static void Bootloader_SPI_Init(void);
static uint8_t Bootloader_SPI_SendByte(uint8_t byte);
static void Bootloader_SPI_ReadBuf(uint32_t addr, uint8_t *buf, uint32_t len);
static void Bootloader_WaitBusy(void);
static void Bootloader_CopyFirmware(void);
static void Bootloader_Delay(__IO uint32_t count);

/**
  * @brief  简单延时函数
  * @param  count: 延时计数
  * @retval 无
  */
static void Bootloader_Delay(__IO uint32_t count)
{
    while (count--)
    {
        __NOP();
    }
}

/**
  * @brief  跳转到 APP 区执行
  * @param  无
  * @retval 无（不返回）
  */
static void Bootloader_JumpToApp(void)
{
    uint32_t app_stack;
    uint32_t app_reset;
    void (*app_main)(void);
    int i;

    /* 关闭全局中断 */
    __disable_irq();

    /* 关闭所有外设中断（SysTick 等） */
    SysTick->CTRL = 0;

    /* 关闭所有中断通道 */
    for (i = 0; i < 8; i++)
    {
        NVIC->ICER[i] = 0xFFFFFFFF;
        NVIC->ICPR[i] = 0xFFFFFFFF;
    }

    /* 读取 APP 区域的中断向量表 */
    app_stack = *(volatile uint32_t *)OTA_APP_ADDR;
    app_reset = *(volatile uint32_t *)(OTA_APP_ADDR + 4);

    /* 检查向量表有效性 */
    if ((app_stack >= 0x20000000) && (app_stack < 0x20005000) &&
        (app_reset >= OTA_APP_ADDR) && (app_reset < (OTA_APP_ADDR + OTA_APP_SIZE)))
    {
        /* 设置主栈指针 */
        __set_MSP(app_stack);

        /* 重新映射中断向量表到 APP 区 */
        SCB->VTOR = OTA_APP_ADDR;

        /* 使能全局中断 */
        __enable_irq();

        /* 跳转到 APP */
        app_main = (void (*)(void))app_reset;
        app_main();
    }
    else
    {
        while (1);
    }
}

/**
  * @brief  初始化 SPI2（供 Bootloader 读写 SPI Flash）
  * @param  无
  * @retval 无
  */
static void Bootloader_SPI_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;
    SPI_InitTypeDef SPI_InitStructure;

    RCC_APB2PeriphClockCmd(SPI_FLASH_CS_CLK, ENABLE);
    RCC_APB1PeriphClockCmd(SPI_FLASH_SPI_CLK, ENABLE);

    /* PB13(SCK), PB14(MISO), PB15(MOSI) 复用推挽 */
    GPIO_InitStructure.GPIO_Pin = SPI_FLASH_SCK_PIN | SPI_FLASH_MISO_PIN | SPI_FLASH_MOSI_PIN;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    GPIO_Init(GPIOB, &GPIO_InitStructure);

    /* PB12(CS) 推挽输出 */
    GPIO_InitStructure.GPIO_Pin = SPI_FLASH_CS_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_Init(GPIOB, &GPIO_InitStructure);

    SPI_FLASH_CS_HIGH();

    /* SPI2 主模式配置 */
    SPI_InitStructure.SPI_Direction = SPI_Direction_2Lines_FullDuplex;
    SPI_InitStructure.SPI_Mode = SPI_Mode_Master;
    SPI_InitStructure.SPI_DataSize = SPI_DataSize_8b;
    SPI_InitStructure.SPI_CPOL = SPI_CPOL_Low;
    SPI_InitStructure.SPI_CPHA = SPI_CPHA_1Edge;
    SPI_InitStructure.SPI_NSS = SPI_NSS_Soft;
    SPI_InitStructure.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_8;  /* 72/8=9MHz */
    SPI_InitStructure.SPI_FirstBit = SPI_FirstBit_MSB;
    SPI_InitStructure.SPI_CRCPolynomial = 7;
    SPI_Init(SPI_FLASH_SPI, &SPI_InitStructure);

    SPI_Cmd(SPI_FLASH_SPI, ENABLE);
}

/**
  * @brief  SPI 发送/接收一个字节
  */
static uint8_t Bootloader_SPI_SendByte(uint8_t byte)
{
    while (SPI_I2S_GetFlagStatus(SPI_FLASH_SPI, SPI_I2S_FLAG_TXE) == RESET);
    SPI_I2S_SendData(SPI_FLASH_SPI, byte);
    while (SPI_I2S_GetFlagStatus(SPI_FLASH_SPI, SPI_I2S_FLAG_RXNE) == RESET);
    //while(SPI_I2S_GetFlagStatus(SPI_FLASH_SPI , SPI_I2S_FLAG_RXNE) == RESET)
    return SPI_I2S_ReceiveData(SPI_FLASH_SPI);
}

/**
  * @brief  读取 SPI Flash 状态寄存器
  */
static uint8_t Bootloader_ReadSR(void)
{
    uint8_t byte;
    SPI_FLASH_CS_LOW();
    Bootloader_SPI_SendByte(W25X_ReadStatusReg);
    byte = Bootloader_SPI_SendByte(0xFF);
    SPI_FLASH_CS_HIGH();
    return byte;
}

/**
  * @brief  等待 SPI Flash 空闲
  */
static void Bootloader_WaitBusy(void)
{
    while ((Bootloader_ReadSR() & WIP_Flag) != 0);
}

/**
  * @brief  从 SPI Flash 读取数据
  */
static void Bootloader_SPI_ReadBuf(uint32_t addr, uint8_t *buf, uint32_t len)
{
    uint32_t i;

    SPI_FLASH_CS_LOW();
    Bootloader_SPI_SendByte(W25X_ReadData);
    Bootloader_SPI_SendByte((uint8_t)((addr >> 16) & 0xFF));
    Bootloader_SPI_SendByte((uint8_t)((addr >> 8) & 0xFF));
    Bootloader_SPI_SendByte((uint8_t)(addr & 0xFF));

    for (i = 0; i < len; i++)
    {
        buf[i] = Bootloader_SPI_SendByte(0xFF);
    }

    SPI_FLASH_CS_HIGH();
}

/**
  * @brief  从 SPI Flash 读取固件，写入内部 Flash APP 区
  * @param  无
  * @retval 无
  */
static void Bootloader_CopyFirmware(void)
{
    uint32_t i, j;
    uint32_t remain;
    uint32_t read_addr;
    uint32_t write_addr;
    uint8_t buf[256];
    uint16_t temp;

    Bootloader_SPI_Init();

    /* 擦除 APP 区 */
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPRTERR);

    for (i = OTA_APP_ADDR; i < (OTA_APP_ADDR + OTA_APP_SIZE); i += FLASH_PAGE_SIZE)
    {
        while (FLASH_ErasePage(i) != FLASH_COMPLETE);
    }

    /* 从 SPI Flash 地址0直接复制固件到 APP 区
     * 注意：不使用前4字节作为大小，
     * ota_tcp.c 直接写原始 .bin 数据到 SPI Flash 地址0 */
    read_addr = OTA_SPI_TEMP_ADDR;
    write_addr = OTA_APP_ADDR;
    remain = OTA_APP_SIZE;

    while (remain > 0)
    {
        uint32_t chunk = (remain > sizeof(buf)) ? sizeof(buf) : remain;

        Bootloader_SPI_ReadBuf(read_addr, buf, chunk);

        for (j = 0; j < chunk; j += 2)
        {
            temp = buf[j];
            if (j + 1 < chunk)
                temp |= ((uint16_t)buf[j + 1]) << 8;

            while (FLASH_ProgramHalfWord(write_addr + j, temp) != FLASH_COMPLETE);
        }

        read_addr += chunk;
        write_addr += chunk;
        remain -= chunk;
    }

    FLASH_Lock();
}
/**
  * @brief  主函数
  * @param  无
  * @retval 无
  */
int main(void)
{
    /* 检查升级标志 */
    if (*(volatile uint32_t *)OTA_FLAG_ADDR == OTA_UPDATE_FLAG_VALUE)
    {
        /* 从 SPI Flash 拷贝固件到 APP 区 */
        Bootloader_CopyFirmware();

        /* 清除升级标志 */
        FLASH_Unlock();
        FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPRTERR);
        while (FLASH_ErasePage(OTA_FLAG_ADDR) != FLASH_COMPLETE);
        while (FLASH_ProgramWord(OTA_FLAG_ADDR, OTA_FLAG_RUN_APP) != FLASH_COMPLETE);
        FLASH_Lock();
    }

    /* 跳转到 APP 执行 */
    Bootloader_JumpToApp();

    while (1);
}
