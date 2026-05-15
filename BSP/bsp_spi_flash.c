#include "bsp_spi_flash.h"
#include "bsp_delay.h"

/*******************************************************************************
 * 函数名: SPI_FLASH_Init
 * 描  述: 初始化 SPI2 及 CS 引脚
 * 输  入: 无
 * 输  出: 无
 ******************************************************************************/
void SPI_FLASH_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;
    SPI_InitTypeDef SPI_InitStructure;

    /* 使能 GPIOB 和 SPI2 时钟 */
    RCC_APB2PeriphClockCmd(SPI_FLASH_CS_CLK, ENABLE);
    RCC_APB1PeriphClockCmd(SPI_FLASH_SPI_CLK, ENABLE);

    /* PB13(SCK), PB14(MISO), PB15(MOSI) 复用推挽输出 */
    GPIO_InitStructure.GPIO_Pin = SPI_FLASH_SCK_PIN | SPI_FLASH_MISO_PIN | SPI_FLASH_MOSI_PIN;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    GPIO_Init(GPIOB, &GPIO_InitStructure);

    /* PB12(NSS) 推挽输出，软件控制 CS */
    GPIO_InitStructure.GPIO_Pin = SPI_FLASH_CS_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_Init(GPIOB, &GPIO_InitStructure);

    /* CS 拉高（取消选中） */
    SPI_FLASH_CS_HIGH();

    /* SPI2 配置 */
    SPI_InitStructure.SPI_Direction = SPI_Direction_2Lines_FullDuplex;
    SPI_InitStructure.SPI_Mode = SPI_Mode_Master;
    SPI_InitStructure.SPI_DataSize = SPI_DataSize_8b;
    SPI_InitStructure.SPI_CPOL = SPI_CPOL_Low;
    SPI_InitStructure.SPI_CPHA = SPI_CPHA_1Edge;
    SPI_InitStructure.SPI_NSS = SPI_NSS_Soft;
    SPI_InitStructure.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_4;  /* 72MHz / 4 = 18MHz */
    SPI_InitStructure.SPI_FirstBit = SPI_FirstBit_MSB;
    SPI_InitStructure.SPI_CRCPolynomial = 7;
    SPI_Init(SPI_FLASH_SPI, &SPI_InitStructure);

    SPI_Cmd(SPI_FLASH_SPI, ENABLE);
}

/*******************************************************************************
 * 函数名: SPI_FLASH_SendByte
 * 描  述: SPI 发送一个字节，同时接收一个字节
 * 输  入: byte - 要发送的字节
 * 输  出: 接收到的字节
 ******************************************************************************/
static uint8_t SPI_FLASH_SendByte(uint8_t byte)
{
    /* 等待发送缓冲区空 */
    while (SPI_I2S_GetFlagStatus(SPI_FLASH_SPI, SPI_I2S_FLAG_TXE) == RESET);
    
    /* 发送字节 */
    SPI_I2S_SendData(SPI_FLASH_SPI, byte);
    
    /* 等待接收缓冲区非空 */
    while (SPI_I2S_GetFlagStatus(SPI_FLASH_SPI, SPI_I2S_FLAG_RXNE) == RESET);
    
    /* 返回接收到的字节 */
    return SPI_I2S_ReceiveData(SPI_FLASH_SPI);
}

/*******************************************************************************
 * 函数名: SPI_FLASH_ReadSR
 * 描  述: 读取状态寄存器
 * 输  入: 无
 * 输  出: 状态寄存器值
 ******************************************************************************/
uint8_t SPI_FLASH_ReadSR(void)
{
    uint8_t byte = 0;

    SPI_FLASH_CS_LOW();
    SPI_FLASH_SendByte(W25X_ReadStatusReg);
    byte = SPI_FLASH_SendByte(0xFF);
    SPI_FLASH_CS_HIGH();

    return byte;
}

/*******************************************************************************
 * 函数名: SPI_FLASH_WaitBusy
 * 描  述: 等待 Flash 空闲
 * 输  入: 无
 * 输  出: 无
 ******************************************************************************/
void SPI_FLASH_WaitBusy(void)
{
    while ((SPI_FLASH_ReadSR() & WIP_Flag) != 0);
}

/*******************************************************************************
 * 函数名: SPI_FLASH_WriteEnable
 * 描  述: 使能写操作
 * 输  入: 无
 * 输  出: 无
 ******************************************************************************/
static void SPI_FLASH_WriteEnable(void)
{
    SPI_FLASH_CS_LOW();
    SPI_FLASH_SendByte(W25X_WriteEnable);
    SPI_FLASH_CS_HIGH();
}

/*******************************************************************************
 * 函数名: SPI_FLASH_ReadID
 * 描  述: 读取 Flash ID (JEDEC ID)
 * 输  入: 无
 * 输  出: 16位 ID (manufacturer + memory type)
 ******************************************************************************/
uint16_t SPI_FLASH_ReadID(void)
{
    uint16_t id = 0;

    SPI_FLASH_CS_LOW();
    SPI_FLASH_SendByte(W25X_JedecDeviceID);
    id = SPI_FLASH_SendByte(0xFF);       /* Manufacturer ID */
    id = (id << 8) | SPI_FLASH_SendByte(0xFF);  /* Memory Type + Capacity */
    SPI_FLASH_CS_HIGH();

    return id;
}

/*******************************************************************************
 * 函数名: SPI_FLASH_ReadBuffer
 * 描  述: 读取 Flash 数据
 * 输  入: addr - 读取地址, buf - 数据缓冲区, len - 读取长度
 * 输  出: 无
 ******************************************************************************/
void SPI_FLASH_ReadBuffer(uint32_t addr, uint8_t *buf, uint32_t len)
{
    uint32_t i;

    SPI_FLASH_CS_LOW();
    SPI_FLASH_SendByte(W25X_ReadData);
    SPI_FLASH_SendByte((uint8_t)((addr >> 16) & 0xFF));
    SPI_FLASH_SendByte((uint8_t)((addr >> 8) & 0xFF));
    SPI_FLASH_SendByte((uint8_t)(addr & 0xFF));

    for (i = 0; i < len; i++)
    {
        buf[i] = SPI_FLASH_SendByte(0xFF);
    }

    SPI_FLASH_CS_HIGH();
}

/*******************************************************************************
 * 函数名: SPI_FLASH_WritePage
 * 描  述: 写入一页数据（最多 256 字节）
 * 输  入: page_addr - 页起始地址, data - 数据指针, len - 数据长度
 * 输  出: 无
 ******************************************************************************/
void SPI_FLASH_WritePage(uint32_t page_addr, uint8_t *data, uint16_t len)
{
    uint16_t i;

    if (len > SPI_FLASH_PAGE_SIZE)
    {
        len = SPI_FLASH_PAGE_SIZE;
    }

    SPI_FLASH_WriteEnable();

    SPI_FLASH_CS_LOW();
    SPI_FLASH_SendByte(W25X_PageProgram);
    SPI_FLASH_SendByte((uint8_t)((page_addr >> 16) & 0xFF));
    SPI_FLASH_SendByte((uint8_t)((page_addr >> 8) & 0xFF));
    SPI_FLASH_SendByte((uint8_t)(page_addr & 0xFF));

    for (i = 0; i < len; i++)
    {
        SPI_FLASH_SendByte(data[i]);
    }

    SPI_FLASH_CS_HIGH();

    SPI_FLASH_WaitBusy();
}

/*******************************************************************************
 * 函数名: SPI_FLASH_WriteBuffer
 * 描  述: 写入任意长度数据到 Flash（自动处理跨页和多页）
 * 输  入: addr - 写入地址, data - 数据指针, len - 数据长度
 * 输  出: 无
 ******************************************************************************/
void SPI_FLASH_WriteBuffer(uint32_t addr, uint8_t *data, uint32_t len)
{
    uint32_t page_offset;
    uint16_t write_len;

    while (len > 0)
    {
        /* 计算当前页内还剩多少字节 */
        page_offset = addr % SPI_FLASH_PAGE_SIZE;
        write_len = SPI_FLASH_PAGE_SIZE - page_offset;
        if (write_len > len)
        {
            write_len = (uint16_t)len;
        }

        /* 写入当前页 */
        SPI_FLASH_WritePage(addr, data, write_len);

        addr += write_len;
        data += write_len;
        len -= write_len;
    }
}

/*******************************************************************************
 * 函数名: SPI_FLASH_EraseSector
 * 描  述: 擦除一个扇区（4KB）
 * 输  入: sector_addr - 扇区起始地址
 * 输  出: 无
 ******************************************************************************/
void SPI_FLASH_EraseSector(uint32_t sector_addr)
{
    SPI_FLASH_WriteEnable();

    SPI_FLASH_CS_LOW();
    SPI_FLASH_SendByte(W25X_SectorErase);
    SPI_FLASH_SendByte((uint8_t)((sector_addr >> 16) & 0xFF));
    SPI_FLASH_SendByte((uint8_t)((sector_addr >> 8) & 0xFF));
    SPI_FLASH_SendByte((uint8_t)(sector_addr & 0xFF));
    SPI_FLASH_CS_HIGH();

    SPI_FLASH_WaitBusy();
}

/*******************************************************************************
 * 函数名: SPI_FLASH_EraseChip
 * 描  述: 擦除整片 Flash
 * 输  入: 无
 * 输  出: 无
 ******************************************************************************/
void SPI_FLASH_EraseChip(void)
{
    SPI_FLASH_WriteEnable();

    SPI_FLASH_CS_LOW();
    SPI_FLASH_SendByte(W25X_ChipErase);
    SPI_FLASH_CS_HIGH();

    SPI_FLASH_WaitBusy();
}
