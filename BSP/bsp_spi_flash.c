#include "stm32f10x.h"
#include "bsp_spi_flash.h"
#include "ota.h"
#include <string.h>

/* The bootloader and application share this restricted flash port. */
const uint8_t *internal_at(uint32_t a) { return (const uint8_t *)a; }

static int writable(uint32_t a, uint32_t n)
{
    if (n > INT_PAGE || (a & 1u)) return 0;
    return (a >= APP_BASE && a + n <= APP_BASE + APP_LIMIT && a < APP_BASE + APP_LIMIT) ||
           (a >= RECORD_A && a < RECORD_B + INT_PAGE && a + n <= RECORD_B + INT_PAGE);
}

int internal_erase(uint32_t a)
{
    if ((a % INT_PAGE) || !writable(a, INT_PAGE)) return 0;
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPRTERR);
    FLASH_Status result = FLASH_ErasePage(a);
    FLASH_Lock();
    if (result != FLASH_COMPLETE) return 0;
    for (unsigned i = 0; i < INT_PAGE; ++i)
        if (internal_at(a)[i] != 0xff) return 0;
    return 1;
}

int internal_write(uint32_t a, const void *src, uint32_t n)
{
    const uint8_t *p = src;
    if (!n || n > INT_PAGE || !writable(a, (n + 1u) & ~1u)) return 0;
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPRTERR);
    int ok = 1;
    for (uint32_t i = 0; i < n; i += 2) {
        uint16_t value = p[i] | ((i + 1 < n ? p[i+1] : 0xffu) << 8);
        if (value != 0xffff && FLASH_ProgramHalfWord(a + i, value) != FLASH_COMPLETE) {
            ok = 0;
            break;
        }
    }
    FLASH_Lock();
    return ok && !memcmp(internal_at(a), src, n);
}

/* PB12 CS, PB13 SCK, PB14 MISO (floating input), PB15 MOSI.
 * Bound each peripheral wait and propagate a latched bus error. */
static int bus_ok;
static void select_chip(void) { GPIOB->BRR = GPIO_Pin_12; }
static void release_chip(void) { GPIOB->BSRR = GPIO_Pin_12; }

static uint8_t transfer(uint8_t tx)
{
    if (!bus_ok) return 0xff;
    uint32_t limit = 100000;
    while (!(SPI2->SR & SPI_SR_TXE))
        if (!--limit) { bus_ok = 0; return 0xff; }
    SPI2->DR = tx;
    limit = 100000;
    while (!(SPI2->SR & SPI_SR_RXNE))
        if (!--limit) { bus_ok = 0; return 0xff; }
    return (uint8_t)SPI2->DR;
}

static uint8_t status(void)
{
    select_chip();
    transfer(0x05);
    uint8_t sr = transfer(0xff);
    release_chip();
    return sr;
}

static int ready(void)
{
    for (uint32_t i = 0; bus_ok && i < 1000000; ++i)
        if (!(status() & 1)) return bus_ok;
    return 0;
}

int nor_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN;
    RCC->APB1ENR |= RCC_APB1ENR_SPI2EN;
    release_chip();
    GPIOB->CRH = (GPIOB->CRH & 0xffffu) | 0xb4b30000u;
    SPI2->CR1 = 0;
    SPI2->CR1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI |
                SPI_CR1_BR_1 | SPI_CR1_SPE; /* PCLK1 / 8 */
    bus_ok = 1;
    if (!ready()) return 0;
    select_chip();
    transfer(0x9f);
    uint8_t maker = transfer(0xff);
    uint8_t family = transfer(0xff);
    uint8_t size = transfer(0xff);
    release_chip();
    return bus_ok && maker == 0xef && family == 0x40 && size == 0x17;
}

static int address(uint8_t op, uint32_t a, uint32_t len)
{
    uint32_t offset = a % SLOT_BACKUP;
    if (!bus_ok || a >= 2 * SLOT_BACKUP || len > APP_LIMIT || offset + len > APP_LIMIT)
        return 0;
    if (op != 0x03) {
        select_chip();
        transfer(0x06);
        release_chip();
        if (!(status() & 2u) || !bus_ok) return 0;
    }
    select_chip();
    transfer(op);
    transfer((uint8_t)(a >> 16));
    transfer((uint8_t)(a >> 8));
    transfer((uint8_t)a);
    return 1;
}

int nor_read(uint32_t a, uint8_t *p, uint32_t n)
{
    if (!address(0x03, a, n)) return 0;
    while (n--) *p++ = transfer(0xff);
    release_chip();
    return bus_ok;
}

int nor_write(uint32_t a, const uint8_t *p, uint32_t n)
{
    if (!n || n > NOR_PAGE - a % NOR_PAGE || !address(0x02, a, n)) return 0;
    while (n--) transfer(*p++);
    release_chip();
    return ready();
}

int nor_erase(uint32_t a)
{
    if (a % NOR_SECTOR || !address(0x20, a, NOR_SECTOR)) return 0;
    release_chip();
    return ready();
}
