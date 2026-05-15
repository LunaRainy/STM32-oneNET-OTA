#include "esp8266_ota.h"
#include "bsp_spi_flash.h"
#include "string.h"

/* CRC32 查找表 */
static const uint32_t crc32_table[] = {
    0x00000000, 0x77073096, 0xEE0E612C, 0x990951BA,
    0x076DC419, 0x706AF48F, 0xE963A535, 0x9E6495A3,
    0x0EDB8832, 0x79DCB8A4, 0xE0D5E91E, 0x97D2D988,
    0x09B64C2B, 0x7EB17CBD, 0xE7B82D07, 0x90BF1D91,
    0x1DB71064, 0x6AB020F2, 0xF3B97148, 0x84BE41DE,
    0x1ADAD47D, 0x6DDDE4EB, 0xF4D4B551, 0x83D385C7,
    0x136C9856, 0x646BA8C0, 0xFD62F97A, 0x8A65C9EC,
    0x14015C4F, 0x63066CD9, 0xFA0F3D63, 0x8D080DF5,
    0x3B6E20C8, 0x4C69105E, 0xD56041E4, 0xA2677172,
    0x3C03E4D1, 0x4B04D447, 0xD20D85FD, 0xA50AB56B,
    0x35B5A8FA, 0x42B2986C, 0xDBBBC9D6, 0xACBCF940,
    0x32D86CE3, 0x45DF5C75, 0xDCD60DCF, 0xABD13D59,
    0x26D930AC, 0x51DE003A, 0xC8D75180, 0xBFD06116,
    0x21B4F4B5, 0x56B3C423, 0xCFBA9599, 0xB8BDA50F,
    0x2802B89E, 0x5F058808, 0xC60CD9B2, 0xB10BE924,
    0x2F6F7C87, 0x58684C11, 0xC1611DAB, 0xB6662D3D,
    0x76DC4190, 0x01DB7106, 0x98D220BC, 0xEFD5102A,
    0x71B18589, 0x06B6B51F, 0x9FBFE4A5, 0xE8B8D433,
    0x7807C9A2, 0x0F00F934, 0x9609A88E, 0xE10E9818,
    0x7F6A0DBB, 0x086D3D2D, 0x91646C97, 0xE6635C01,
    0x6B6B51F4, 0x1C6C6162, 0x856530D8, 0xF262004E,
    0x6C0695ED, 0x1B01A57B, 0x8208F4C1, 0xF50FC457,
    0x65B0D9C6, 0x12B7E950, 0x8BBEB8EA, 0xFCB9887C,
    0x62DD1DDF, 0x15DA2D49, 0x8CD37CF3, 0xFBD44C65,
    0x4DB26158, 0x3AB551CE, 0xA3BC0074, 0xD4BB30E2,
    0x4ADFA541, 0x3DD895D7, 0xA4D1C46D, 0xD3D6F4FB,
    0x4369E96A, 0x346ED9FC, 0xAD678846, 0xDA60B8D0,
    0x44042D73, 0x33031DE5, 0xAA0A4C5F, 0xDD0D7CC9,
    0x5005713C, 0x270241AA, 0xBE0B1010, 0xC90C2086,
    0x5768B525, 0x206F85B3, 0xB966D409, 0xCE61E49F,
    0x5EDEF90E, 0x29D9C998, 0xB0D09822, 0xC7D7A8B4,
    0x59B33D17, 0x2EB40D81, 0xB7BD5C3B, 0xC0BA6CAD,
    0xEDB88320, 0x9ABFB3B6, 0x03B6E20C, 0x74B1D29A,
    0xEAD54739, 0x9DD277AF, 0x04DB2615, 0x73DC1683,
    0xE3630B12, 0x94643B84, 0x0D6D6A3E, 0x7A6A5AA8,
    0xE40ECF0B, 0x9309FF9D, 0x0A00AE27, 0x7D079EB1,
    0xF00F9344, 0x8708A3D2, 0x1E01F268, 0x6906C2FE,
    0xF762575D, 0x806567CB, 0x196C3671, 0x6E6B06E7,
    0xFED41B76, 0x89D32BE0, 0x10DA7A5A, 0x67DD4ACC,
    0xF9B9DF6F, 0x8EBEEFF9, 0x17B7BE43, 0x60B08ED5,
    0xD6D6A3E8, 0xA1D1937E, 0x38D8C2C4, 0x4FDFF252,
    0xD1BB67F1, 0xA6BC5767, 0x3FB506DD, 0x48B2364B,
    0xD80D2BDA, 0xAF0A1B4C, 0x36034AF6, 0x41047A60,
    0xDF60EFC3, 0xA867DF55, 0x316E8EEF, 0x4669BE79,
    0xCB61B38C, 0xBC66831A, 0x256FD2A0, 0x5268E236,
    0xCC0C7795, 0xBB0B4703, 0x220216B9, 0x5505262F,
    0xC5BA3BBE, 0xB2BD0B28, 0x2BB45A92, 0x5CB36A04,
    0xC2D7FFA7, 0xB5D0CF31, 0x2CD99E8B, 0x5BDEAE1D,
    0x9B64C2B0, 0xEC63F226, 0x756AA39C, 0x026D930A,
    0x9C0906A9, 0xEB0E363F, 0x72076785, 0x05005713,
    0x95BF4A82, 0xE2B87A14, 0x7BB12BAE, 0x0CB61B38,
    0x92D28E9B, 0xE5D5BE0D, 0x7CDCEFB7, 0x0BDBDF21,
    0x86D3D2D4, 0xF1D4E242, 0x68DDB3F8, 0x1FDA836E,
    0x81BE16CD, 0xF6B9265B, 0x6FB077E1, 0x18B74777,
    0x88085AE6, 0xFF0F6A70, 0x66063BCA, 0x11010B5C,
    0x8F659EFF, 0xF862AE69, 0x616BFFD3, 0x166CCF45,
    0xA00AE278, 0xD70DD2EE, 0x4E048354, 0x3903B3C2,
    0xA7672661, 0xD06016F7, 0x4969474D, 0x3E6E77DB,
    0xAED16A4A, 0xD9D65ADC, 0x40DF0B66, 0x37D83BF0,
    0xA9BCAE53, 0xDEBB9EC5, 0x47B2CF7F, 0x30B5FFE9,
    0xBDBDF21C, 0xCABAC28A, 0x53B39330, 0x24B4A3A6,
    0xBAD03605, 0xCDD70693, 0x54DE5729, 0x23D967BF,
    0xB3667A2E, 0xC4614AB8, 0x5D681B02, 0x2A6F2B94,
    0xB40BBE37, 0xC30C8EA1, 0x5A05DF1B, 0x2D02EF8D
};

/* OTA 控制结构体实例 */
static OTA_Control g_otaCtrl;

/*******************************************************************************
 * 函数名: OTA_Init
 * 描  述: 初始化 OTA 模块
 * 输  入: 无
 * 输  出: 无
 ******************************************************************************/
void OTA_Init(void)
{
    g_otaCtrl.status = OTA_IDLE;
    g_otaCtrl.total_len = 0;
    g_otaCtrl.received_len = 0;
    g_otaCtrl.expected_crc32 = 0;

    /* 初始化 SPI Flash */
    SPI_FLASH_Init();
}

/*******************************************************************************
 * 函数名: OTA_GetStatus
 * 描  述: 获取当前 OTA 状态
 * 输  入: 无
 * 输  出: 当前状态
 ******************************************************************************/
OTA_Status OTA_GetStatus(void)
{
    return g_otaCtrl.status;
}

/*******************************************************************************
 * 函数名: OTA_CalcCRC32
 * 描  述: 计算 CRC32 校验值
 * 输  入: data - 数据指针, len - 数据长度
 * 输  出: CRC32 值
 ******************************************************************************/
uint32_t OTA_CalcCRC32(uint8_t *data, uint32_t len)
{
    uint32_t crc = 0xFFFFFFFF;
    uint32_t i;

    for (i = 0; i < len; i++)
    {
        crc = crc32_table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    }

    return crc ^ 0xFFFFFFFF;
}

/*******************************************************************************
 * 函数名: OTA_Start
 * 描  述: 开始 OTA 升级，擦除 SPI Flash OTA 临时存储区
 * 输  入: total_len - 固件总长度, crc32 - 期望的 CRC32 值
 * 输  出: 0 - 成功, 1 - 失败
 ******************************************************************************/
uint8_t OTA_Start(uint32_t total_len, uint32_t crc32)
{
    uint32_t i;

    /* 参数检查 */
    if ((total_len == 0) || (total_len > OTA_SPI_TEMP_SIZE))
    {
        return 1; /* 参数错误 */
    }

    /* ============================================================
     * 关键步骤：擦除 SPI Flash 中的 OTA 临时存储区
     * W25Q64 必须先擦除（全写 0xFF）才能正确写入数据
     * OTA_SPI_TEMP_SIZE = 64KB = 16个扇区（每扇区4KB）
     * ============================================================ */
    for (i = 0; i < OTA_SPI_TEMP_SIZE; i += SPI_FLASH_SECTOR_SIZE)
    {
        SPI_FLASH_EraseSector(OTA_SPI_TEMP_ADDR + i);
    }

    /* 初始化控制结构 */
    g_otaCtrl.status = OTA_STARTED;
    g_otaCtrl.total_len = total_len;
    g_otaCtrl.received_len = 0;
    g_otaCtrl.expected_crc32 = crc32;

    return 0; /* 成功 */
}

/*******************************************************************************
 * 函数名: OTA_WriteData
 * 描  述: 写入一包固件数据到 SPI Flash 临时存储区
 * 输  入: offset - 数据在固件中的偏移, data - 数据指针, len - 数据长度
 * 输  出: 0 - 成功, 1 - 失败
 ******************************************************************************/
uint8_t OTA_WriteData(uint32_t offset, uint8_t *data, uint16_t len)
{
    /* 检查状态 */
    if ((g_otaCtrl.status != OTA_STARTED) && (g_otaCtrl.status != OTA_RECEIVING))
    {
        return 1;
    }

    /* 检查参数：确保不超出固件总长度 */
    if ((offset + len) > g_otaCtrl.total_len)
    {
        g_otaCtrl.status = OTA_ERROR;
        return 1;
    }

    /* 检查参数：确保不超出 SPI Flash 预留的 OTA 临时区边界 */
    if ((offset + len) > OTA_SPI_TEMP_SIZE)
    {
        g_otaCtrl.status = OTA_ERROR;
        return 1;
    }

    /* 写入 SPI Flash（注意：W25Q64 需要先擦除再写入，
     * 擦除操作已在 OTA_Start() 中完成，此处直接写入即可） */
    SPI_FLASH_WriteBuffer(OTA_SPI_TEMP_ADDR + offset, data, len);

    /* 更新接收状态 */
    g_otaCtrl.received_len += len;
    g_otaCtrl.status = OTA_RECEIVING;

    return 0;
}

/*******************************************************************************
 * 函数名: OTA_Finish
 * 描  述: 完成 OTA 升级，校验 CRC 并设置升级标志
 * 输  入: 无
 * 输  出: 0 - 成功, 1 - 失败
 ******************************************************************************/
uint8_t OTA_Finish(void)
{
    uint32_t calc_crc;
    uint32_t i;
    uint8_t temp_buf[64];
    uint32_t remain;
    uint32_t read_addr;

    /* 检查状态 */
    if (g_otaCtrl.status != OTA_RECEIVING)
    {
        return 1;
    }

    /* 检查是否接收完整 */
    if (g_otaCtrl.received_len != g_otaCtrl.total_len)
    {
        g_otaCtrl.status = OTA_ERROR;
        return 1;
    }

    /* CRC32 校验 */
    if (g_otaCtrl.expected_crc32 != 0)
    {
        calc_crc = 0xFFFFFFFF;
        read_addr = OTA_SPI_TEMP_ADDR;
        remain = g_otaCtrl.total_len;

        while (remain > 0)
        {
            uint32_t chunk = (remain > sizeof(temp_buf)) ? sizeof(temp_buf) : remain;

            /* 从 SPI Flash 读取数据 */
            SPI_FLASH_ReadBuffer(read_addr, temp_buf, chunk);

            /* 计算 CRC */
            for (i = 0; i < chunk; i++)
            {
                calc_crc = crc32_table[(calc_crc ^ temp_buf[i]) & 0xFF] ^ (calc_crc >> 8);
            }

            read_addr += chunk;
            remain -= chunk;
        }
        calc_crc ^= 0xFFFFFFFF;

        if (calc_crc != g_otaCtrl.expected_crc32)
        {
            g_otaCtrl.status = OTA_ERROR;
            return 1; /* CRC 校验失败 */
        }
    }

    /* 擦除升级标志位所在的页 */
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPRTERR);
    while (FLASH_ErasePage(OTA_FLAG_ADDR) != FLASH_COMPLETE);

    /* 设置升级标志 */
    while (FLASH_ProgramWord(OTA_FLAG_ADDR, OTA_FLAG_VALUE) != FLASH_COMPLETE);
    FLASH_Lock();

    /* 验证标志是否写入成功 */
    if (*(volatile uint32_t *)OTA_FLAG_ADDR != OTA_FLAG_VALUE)
    {
        g_otaCtrl.status = OTA_ERROR;
        return 1;
    }

    g_otaCtrl.status = OTA_COMPLETE;
    return 0;
}

/*******************************************************************************
 * 函数名: OTA_Cancel
 * 描  述: 取消 OTA 升级，清理标志位
 * 输  入: 无
 * 输  出: 无
 ******************************************************************************/
void OTA_Cancel(void)
{
    g_otaCtrl.status = OTA_IDLE;
    g_otaCtrl.total_len = 0;
    g_otaCtrl.received_len = 0;

    OTA_ClearUpdateFlag();
}

/*******************************************************************************
 * 函数名: OTA_SetUpdateFlag
 * 描  述: 设置升级标志
 * 输  入: 无
 * 输  出: 无
 ******************************************************************************/
void OTA_SetUpdateFlag(void)
{
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPRTERR);
    while (FLASH_ErasePage(OTA_FLAG_ADDR) != FLASH_COMPLETE);
    while (FLASH_ProgramWord(OTA_FLAG_ADDR, OTA_FLAG_VALUE) != FLASH_COMPLETE);
    FLASH_Lock();
}

/*******************************************************************************
 * 函数名: OTA_ClearUpdateFlag
 * 描  述: 清除升级标志
 * 输  入: 无
 * 输  出: 无
 ******************************************************************************/
void OTA_ClearUpdateFlag(void)
{
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPRTERR);
    while (FLASH_ErasePage(OTA_FLAG_ADDR) != FLASH_COMPLETE);
    while (FLASH_ProgramWord(OTA_FLAG_ADDR, OTA_FLAG_CLEAR) != FLASH_COMPLETE);
    FLASH_Lock();
}

/*******************************************************************************
 * 函数名: OTA_CheckUpdateFlag
 * 描  述: 检查是否有升级标志
 * 输  入: 无
 * 输  出: 1 - 需要升级, 0 - 正常
 ******************************************************************************/
uint8_t OTA_CheckUpdateFlag(void)
{
    if (*(volatile uint32_t *)OTA_FLAG_ADDR == OTA_FLAG_VALUE)
    {
        return 1;
    }
    return 0;
}

/*******************************************************************************
 * 函数名: OTA_CopyFromSPIFlash
 * 描  述: 从 SPI Flash 读取固件，写入内部 Flash APP 区
 *         供 Bootloader 在检测到升级标志后调用
 * 输  入: 无
 * 输  出: 无
 ******************************************************************************/
void OTA_CopyFromSPIFlash(void)
{
    uint32_t i;
    uint32_t remain;
    uint32_t read_addr;
    uint32_t write_addr;
    uint8_t buf[256];

    /* 擦除 APP 区 */
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPRTERR);
    for (i = OTA_APP_ADDR; i < (OTA_APP_ADDR + OTA_APP_SIZE); i += FLASH_PAGE_SIZE)
    {
        while (FLASH_ErasePage(i) != FLASH_COMPLETE);
    }

    /* 从 SPI Flash 读取并写入内部 Flash */
    read_addr = OTA_SPI_TEMP_ADDR;
    write_addr = OTA_APP_ADDR;
    remain = OTA_APP_SIZE;

    while (remain > 0)
    {
        uint32_t chunk = (remain > sizeof(buf)) ? sizeof(buf) : remain;
        uint32_t j;
        uint16_t temp;

        /* 从 SPI Flash 读取 */
        SPI_FLASH_ReadBuffer(read_addr, buf, chunk);

        /* 写入内部 Flash（按半字） */
        for (j = 0; j < chunk; j += 2)
        {
            temp = buf[j];
            if (j + 1 < chunk)
            {
                temp |= ((uint16_t)buf[j + 1]) << 8;
            }
            while (FLASH_ProgramHalfWord(write_addr + j, temp) != FLASH_COMPLETE);
        }

        read_addr += chunk;
        write_addr += chunk;
        remain -= chunk;
    }

    FLASH_Lock();

    /* 清除升级标志 */
    while (FLASH_ErasePage(OTA_FLAG_ADDR) != FLASH_COMPLETE);
    while (FLASH_ProgramWord(OTA_FLAG_ADDR, 0x00000000) != FLASH_COMPLETE);
}
