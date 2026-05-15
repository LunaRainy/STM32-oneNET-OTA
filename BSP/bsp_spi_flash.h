#ifndef __BSP_SPI_FLASH_H
#define __BSP_SPI_FLASH_H

#include "stm32f10x.h"

/* SPI2 引脚定义：NSS(PB12), SCK(PB13), MISO(PB14), MOSI(PB15) */
#define SPI_FLASH_CS_PORT       GPIOB
#define SPI_FLASH_CS_PIN        GPIO_Pin_12
#define SPI_FLASH_CS_CLK        RCC_APB2Periph_GPIOB

#define SPI_FLASH_SPI           SPI2
#define SPI_FLASH_SPI_CLK       RCC_APB1Periph_SPI2

#define SPI_FLASH_SCK_PIN       GPIO_Pin_13
#define SPI_FLASH_MISO_PIN      GPIO_Pin_14
#define SPI_FLASH_MOSI_PIN      GPIO_Pin_15

/* CS 控制 */
#define SPI_FLASH_CS_LOW()      GPIO_ResetBits(SPI_FLASH_CS_PORT, SPI_FLASH_CS_PIN)
#define SPI_FLASH_CS_HIGH()     GPIO_SetBits(SPI_FLASH_CS_PORT, SPI_FLASH_CS_PIN)

/* W25Qxx 指令集 */
#define W25X_WriteEnable        0x06
#define W25X_WriteDisable       0x04
#define W25X_ReadStatusReg      0x05
#define W25X_WriteStatusReg     0x01
#define W25X_ReadData           0x03
#define W25X_FastReadData       0x0B
#define W25X_PageProgram        0x02
#define W25X_SectorErase        0x20    /* 4KB 扇区擦除 */
#define W25X_BlockErase32       0x52    /* 32KB 块擦除 */
#define W25X_BlockErase64       0xD8    /* 64KB 块擦除 */
#define W25X_ChipErase          0xC7
#define W25X_PowerDown          0xB9
#define W25X_ReleasePowerDown   0xAB
#define W25X_DeviceID           0xAB
#define W25X_ManufactDeviceID   0x90
#define W25X_JedecDeviceID      0x9F

/* W25Qxx 状态寄存器位 */
#define WIP_Flag                0x01    /* Busy flag */
#define WEL_Flag                0x02    /* Write enable latch */

/* W25Qxx 容量 */
#define W25Q16_CAPACITY         0x200000    /* 2MB = 16Mbit */
#define W25Q32_CAPACITY         0x400000    /* 4MB = 32Mbit */
#define W25Q64_CAPACITY         0x800000    /* 8MB = 64Mbit */

/* W25Qxx 页/扇区/块大小 */
#define SPI_FLASH_PAGE_SIZE     256
#define SPI_FLASH_SECTOR_SIZE   4096        /* 4KB */
#define SPI_FLASH_BLOCK32_SIZE  32768       /* 32KB */
#define SPI_FLASH_BLOCK64_SIZE  65536       /* 64KB */

/* OTA 在 SPI Flash 中的偏移地址（从 0 开始） */
#define OTA_SPI_FLASH_BASE      0x00000000  /* SPI Flash 起始偏移 */
#define OTA_SPI_FLASH_SIZE      0x00010000  /* 预留 64KB 给 OTA 固件 */

/* 函数声明 */
void SPI_FLASH_Init(void);
uint16_t SPI_FLASH_ReadID(void);
void SPI_FLASH_EraseSector(uint32_t sector_addr);
void SPI_FLASH_EraseChip(void);
void SPI_FLASH_WritePage(uint32_t page_addr, uint8_t *data, uint16_t len);
void SPI_FLASH_WriteBuffer(uint32_t addr, uint8_t *data, uint32_t len);
void SPI_FLASH_ReadBuffer(uint32_t addr, uint8_t *buf, uint32_t len);
uint8_t SPI_FLASH_ReadSR(void);
void SPI_FLASH_WaitBusy(void);

#endif /* __BSP_SPI_FLASH_H */
