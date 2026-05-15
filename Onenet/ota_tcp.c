/**
  ******************************************************************************
  * @file    ota_tcp.c
  * @brief   TCP 直推 OTA - 纯本地方案，不依赖云平台
  *
  *  关键设计：
  *    ESP8266_WaitRecive() 要求数据流"停稳"才返回 OK，
  *    但 PC 连续推送时 UART 数据从不间断 → WaitRecive 永远不返回。
  *
  *    解决方案：
  *    不依赖 WaitRecive，直接在 OTA_TCP_Process 里轮询
  *    esp8266_cnt，有数据就复制到本地缓冲区 local_buf，
  *    在 local_buf 中做 +IPD 帧解析 + 数据提取。
  ******************************************************************************
**/

#include "stm32f10x.h"
#include "ota_tcp.h"
#include "esp8266.h"
#include "bsp_spi_flash.h"
#include "bsp_oled.h"
#include "bsp_delay.h"
#include "bsp_usart.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* ESP8266 中断接收缓冲区 */
extern unsigned char esp8266_buf[2048];
extern unsigned short esp8266_cnt;

/* OTA 本地累积缓冲区 — 用于连续数据接收 */
#define LOCAL_BUF_SIZE   2048
static uint8_t  local_buf[LOCAL_BUF_SIZE];
static uint16_t local_idx = 0;

static uint32_t g_received = 0;
static volatile uint8_t g_ota_ready = 0;

void OTA_SetUpdateFlag(void);

/* ===================================================
 * 安全的从 esp8266_buf 复制新数据到 local_buf
 * （不依赖 WaitRecive，只要计数变了就复制）
 * =================================================== */
static void CopyFromEspBuf(void)
{
    uint16_t cnt;

    /* 读当前计数（原子操作，单字节） */
    cnt = esp8266_cnt;
    if (cnt == 0) return;

    /* 如果本地缓冲区快满了，先丢弃旧数据 */
    if (local_idx + cnt > LOCAL_BUF_SIZE - 4)
    {
        /* 保留最后 64 字节（可能包含 +IPD 帧头） */
        uint16_t keep = (local_idx > 64) ? 64 : local_idx;
        memmove(local_buf, local_buf + local_idx - keep, keep);
        local_idx = keep;
    }

    /* 复制新数据到本地缓冲区 */
    {
        uint16_t space = LOCAL_BUF_SIZE - local_idx - 1;
        uint16_t copy = (cnt < space) ? cnt : space;
        uint16_t i;
        for (i = 0; i < copy; i++)
        {
            local_buf[local_idx + i] = esp8266_buf[i];
        }
        local_idx += copy;
        local_buf[local_idx] = '\0';
    }

    /* 清空 ESP8266 缓冲区 */
    esp8266_cnt = 0;
    memset(esp8266_buf, 0, sizeof(esp8266_buf));
}

/* ===================================================
 * 在 local_buf 中搜索 +IPD 帧，提取数据
 * 返回 0=还没收完，1=处理了一帧
 * =================================================== */
static uint8_t ProcessIPDFrame(void)
{
    char *pIPD, *pComma, *pColon, *pData;
    char lenStr[16];
    uint16_t pktLen, headerLen;

    if (local_idx < 10) return 0;  /* 太短，等更多数据 */

    /* 查找 +IPD 帧头 */
    pIPD = strstr((char*)local_buf, "+IPD,");
    if (pIPD == NULL)
    {
        /* 没有 +IPD，丢弃数据（可能是 CONNECT 等杂数据） */
        local_idx = 0;
        return 0;
    }

    /* 如果 +IPD 不在开头，删掉前面的杂数据 */
    if (pIPD != (char*)local_buf)
    {
        uint16_t discard = (uint16_t)(pIPD - (char*)local_buf);
        memmove(local_buf, local_buf + discard, local_idx - discard);
        local_idx -= discard;
        local_buf[local_idx] = '\0';
        pIPD = (char*)local_buf;  /* 现在就在开头 */
    }

    /* 解析: +IPD,通道号,长度:数据 */
    /* 跳过 "+IPD," */
    pComma = strchr((char*)local_buf + 5, ',');
    if (pComma == NULL) return 0;  /* 还没收到完整帧头 */
    pComma++;

    /* 找冒号 */
    pColon = strchr(pComma, ':');
    if (pColon == NULL) return 0;  /* 还没收到完整帧头 */

    /* 提取长度 */
    {
        uint16_t n = (uint16_t)(pColon - pComma);
        if (n > 15) n = 15;
        memcpy(lenStr, pComma, n);
        lenStr[n] = '\0';
    }
    pktLen = (uint16_t)atoi(lenStr);
    if (pktLen == 0) { local_idx = 0; return 0; }

    pData = pColon + 1;
    headerLen = (uint16_t)(pData - (char*)local_buf);

    /* 检查是否收够了整帧 */
    if (local_idx < headerLen + pktLen) return 0;  /* 还没收完 */

    /* ═══ 写入 W25Q64 ═══ */
    if ((g_received + pktLen) > (64 * 1024))
    {
        UsartPrintf(USART_DEBUG, "OTA: Firmware too large!\r\n");
        local_idx = 0;
        return 0;
    }

    SPI_FLASH_WriteBuffer(g_received, (uint8_t*)pData, pktLen);
    g_received += pktLen;

    /* 进度打印 */
    {
        uint32_t k = g_received / 1024;
        if (k > 0 && (g_received % 1024) < pktLen)
        {
            UsartPrintf(USART_DEBUG, "OTA: %lu KB\r\n", k);
        }
    }

    /* 滑动剩余数据到头部 */
    {
        uint16_t remaining = local_idx - (headerLen + pktLen);
        if (remaining > 0)
        {
            memmove(local_buf, local_buf + headerLen + pktLen, remaining);
        }
        local_idx = remaining;
        local_buf[local_idx] = '\0';
    }

    return 1;
}

/* ===================================================
 * 启动 TCP OTA 服务器
 * =================================================== */
uint8_t OTA_TCP_StartServer(void)
{
    uint32_t i;
    char *ptrIP;
    char lineBuf[20];

    OLED_Clear();
    OLED_ShowCH(0, 0, (u8*)"WiFi Connecting");
    UsartPrintf(USART_DEBUG, "\r\n===== OTA TCP Server =====\r\n");

    /* 1. WiFi 配置 */
    ESP8266_SendCmd("AT+CWMODE=1\r\n", "OK");
    DelayXms(200);
    ESP8266_SendCmd("AT+CWDHCP=1,1\r\n", "OK");
    DelayXms(200);

    ESP8266_Clear();
    Usart_SendString(USART2,
        (unsigned char*)"AT+CWJAP=\"LS\",\"dcf12456\"\r\n",
        strlen("AT+CWJAP=\"LS\",\"dcf12456\"\r\n"));
    UsartPrintf(USART_DEBUG, "Connecting to WiFi...\r\n");
    DelayXms(10000);

    /* 2. 查询 IP */
    ESP8266_Clear();
    ESP8266_SendCmd("AT+CIFSR\r\n", "OK");
    UsartPrintf(USART_DEBUG, "IP INFO:\r\n%s\r\n", esp8266_buf);

    ptrIP = strstr((char*)esp8266_buf, "STAIP,\"");
    if (ptrIP == NULL)
    {
        OLED_Clear();
        OLED_ShowCH(0, 0, (u8*)"WiFi FAIL!");
        while(1);
    }
    ptrIP += 7;

    /* 3. OLED 显示 */
    OLED_Clear();
    OLED_ShowCH(0, 0, (u8*)"OTA READY");
    {
        uint8_t n = 0;
        while (ptrIP[n] != '\"' && ptrIP[n] != '\0' && n < 15)
        {
            lineBuf[n] = ptrIP[n];
            n++;
        }
        lineBuf[n] = '\0';
        OLED_ShowCH(0, 2, (u8*)lineBuf);
    }
    OLED_ShowCH(0, 5, (u8*)"Port:5000");

    /* 4. TCP Server */
    ESP8266_SendCmd("AT+CIPMUX=1\r\n", "OK");
    DelayXms(200);
    ESP8266_SendCmd("AT+CIPSERVER=1,5000\r\n", "OK");
    UsartPrintf(USART_DEBUG, "TCP Server started on port 5000\r\n");

    /* 5. 擦除 SPI Flash */
    UsartPrintf(USART_DEBUG, "Erasing SPI Flash...\r\n");
    for (i = 0; i < 64 * 1024; i += 4096)
        SPI_FLASH_EraseSector(i);
    UsartPrintf(USART_DEBUG, "SPI Flash erased OK\r\n");

    /* 6. 初始化状态 */
    g_received = 0;
    g_ota_ready = 0;
    local_idx = 0;
    memset(local_buf, 0, LOCAL_BUF_SIZE);

    UsartPrintf(USART_DEBUG, "Waiting for PC...\r\n");

    return 0;
}

/* ===================================================
 * OTA 主处理函数 — 在主循环中周期调用
 *
 *  不依赖 ESP8266_WaitRecive()，
 *  直接轮询 esp8266_cnt 复制数据到 local_buf，
 *  在 local_buf 中解析 +IPD 帧。
 * =================================================== */
void OTA_TCP_Process(void)
{
    uint16_t old_idx;

    /* ── 1. 从 esp8266_buf 复制新数据 ── */
    CopyFromEspBuf();
    if (local_idx == 0) return;

    /* ── 2. 检测 PC 连接（CONNECT） ── */
    if (!g_ota_ready)
    {
        /* 在 local_buf 中搜索 CONNECT */
        if (strstr((char*)local_buf, "CONNECT") != NULL)
        {
            g_ota_ready = 1;
            OLED_Clear();
            OLED_ShowCH(0, 0, (u8*)"OTA Receiving");
            UsartPrintf(USART_DEBUG, "OTA: PC connected!\r\n");

            /* 保留 CONNECT 之后的 +IPD 数据，避免第一包丢失 */
            {
                char *pIPD = strstr((char*)local_buf, "+IPD,");
                if (pIPD != NULL)
                {
                    uint16_t keep = local_idx - (uint16_t)(pIPD - (char*)local_buf);
                    memmove(local_buf, pIPD, keep);
                    local_idx = keep;
                }
                else
                {
                    local_idx = 0;
                }
            }
            return;
        }
        /* 也可能是杂数据，不管 */
        local_idx = 0;
        return;
    }

    /* ── 3. 检测 PC 断开（,CLOSED） ── */
    if (strstr((char*)local_buf, ",CLOSED") != NULL)
    {
        if (g_received > 0)
        {
            OLED_Clear();
            OLED_ShowCH(0, 0, (u8*)"OTA Complete!");
            OLED_ShowCH(0, 2, (u8*)"Rebooting...");
            UsartPrintf(USART_DEBUG,
                "OTA Done! %lu bytes. Rebooting...\r\n", g_received);
            DelayXms(500);
            OTA_SetUpdateFlag();
            DelayXms(200);
            NVIC_SystemReset();
        }
        else
        {
            UsartPrintf(USART_DEBUG, "OTA: 0 bytes received!\r\n");
        }
        local_idx = 0;
        return;
    }

    /* ── 4. 处理 +IPD 帧 ── */
    old_idx = local_idx;
    ProcessIPDFrame();

    /* 如果没处理却又有数据，可能是杂数据，丢弃 */
    if (local_idx == old_idx && local_idx > 0)
    {
        /* 检查 local_buf 里有没有 "+IPD,"，没有就清 */
        if (strstr((char*)local_buf, "+IPD,") == NULL)
        {
            local_idx = 0;
        }
    }
}
