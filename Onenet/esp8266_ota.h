#ifndef _ESP8266_OTA_H_
#define _ESP8266_OTA_H_

#include "stm32f10x.h"

/* STM32F103C8 每页大小为 1KB */
#ifndef FLASH_PAGE_SIZE
#define FLASH_PAGE_SIZE         1024
#endif

/* ==================== 内部 Flash 分区（APP + 标志区） ==================== */
#define OTA_BOOTLOADER_ADDR     0x08000000  /* Bootloader 起始地址 */
#define OTA_BOOTLOADER_SIZE     0x00002000  /* Bootloader 大小 (8KB) */

#define OTA_APP_ADDR            0x08002000  /* APP 起始地址 */
#define OTA_APP_SIZE            0x0000B000  /* APP 大小 (44KB) */

#define OTA_FLAG_ADDR           0x0800F800  /* 升级标志位地址 */
#define OTA_FLAG_VALUE          0xAAAAAAAA  /* 需要升级的标志值 */
#define OTA_FLAG_CLEAR          0x00000000  /* 清除标志 */

/* ==================== 外部 SPI Flash 分区（OTA 临时存储） ==================== */
#define OTA_SPI_TEMP_ADDR       0x00000000  /* SPI Flash 中 OTA 固件存储起始偏移 */
#define OTA_SPI_TEMP_SIZE       0x00010000  /* 预留 64KB 给 OTA 固件 */

/* ==================== OTA 状态 ==================== */
typedef enum {
    OTA_IDLE = 0,           /* 空闲状态 */
    OTA_STARTED,            /* 开始接收固件 */
    OTA_RECEIVING,          /* 接收固件数据中 */
    OTA_COMPLETE,           /* 固件接收完成 */
    OTA_ERROR               /* 出错 */
} OTA_Status;

/* OTA 控制结构体 */
typedef struct {
    volatile OTA_Status status;     /* OTA 状态 */
    uint32_t total_len;              /* 固件总长度 */
    uint32_t received_len;           /* 已接收长度 */
    uint32_t expected_crc32;         /* 期望的 CRC32 校验值 */
    uint8_t  packet_buf[256];        /* 数据包临时缓冲区 */
} OTA_Control;

/* 函数声明 */
void OTA_Init(void);
OTA_Status OTA_GetStatus(void);
uint8_t OTA_Start(uint32_t total_len, uint32_t crc32);
uint8_t OTA_WriteData(uint32_t offset, uint8_t *data, uint16_t len);
uint8_t OTA_Finish(void);
void OTA_Cancel(void);

/* 标志操作 */
void OTA_SetUpdateFlag(void);
void OTA_ClearUpdateFlag(void);
uint8_t OTA_CheckUpdateFlag(void);

/* CRC32 计算 */
uint32_t OTA_CalcCRC32(uint8_t *data, uint32_t len);

/* 从 SPI Flash 读取固件到内部 Flash APP 区（供 Bootloader 调用） */
void OTA_CopyFromSPIFlash(void);

#endif /* _ESP8266_OTA_H_ */
