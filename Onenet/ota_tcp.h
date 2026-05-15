/**
  ******************************************************************************
  * @file    ota_tcp.h
  * @author  OTA Team
  * @version V1.0
  * @date    2026-05-03
  * @brief   TCP 直推 OTA 模块头文件
  *          纯本地方案：不依赖任何云平台
  *          设备自动启动 TCP Server，PC 直推固件
  ******************************************************************************
**/

#ifndef _OTA_TCP_H_
#define _OTA_TCP_H_

#include "stm32f10x.h"

/* TCP OTA 状态 */
typedef enum {
    OTA_TCP_IDLE = 0,           /* 空闲状态 */
    OTA_TCP_SERVER_STARTED,     /* TCP 服务器已启动，等待连接 */
    OTA_TCP_RECEIVING,          /* 接收固件数据中 */
    OTA_TCP_COMPLETE,           /* 固件接收完成 */
    OTA_TCP_ERROR               /* 出错 */
} OTA_TCP_Status;

/* 函数声明 */
void OTA_TCP_Init(void);
uint8_t OTA_TCP_StartServer(void);
void OTA_TCP_Process(void);
OTA_TCP_Status OTA_TCP_GetStatus(void);

#endif /* _OTA_TCP_H_ */
