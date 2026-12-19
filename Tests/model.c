/* Desktop model: run the real session, parser, journal and boot policy with
 * in-memory flash. No STM32 headers, register emulation or physical timing. */
#include "ota_tcp.h"
#include "esp8266_ota.h"
#include "bsp_spi_flash.h"
#include "stream.h"
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BASE 0x08000000u
#define SMALL 1025u
#define PACKET (MANIFEST + SMALL)

static uint8_t flash[65536], factory_flash[65536], real_flash[65536];
static uint8_t nor[2*SLOT_BACKUP], wire[APP_LIMIT*2], small[PACKET];
static uint8_t next_small[PACKET], second_flash[65536];
static uint8_t big[MANIFEST+APP_LIMIT], real[MANIFEST+APP_LIMIT];
static size_t wire_len, at, real_len;
static int lost, online, acked, reject_write;
static unsigned ticks;

/* Longjmp drops the whole stack just like a reset. Only flash bytes survive.
 * Cut after every operation, or after writing its first half only. */
static jmp_buf reset_env;
static unsigned operations, cut;
static int torn;
static uint32_t portion(uint32_t n)
{
    return torn && operations+1 == cut ? (n+1)/2 : n;
}
static void checkpoint(void)
{
    if (++operations == cut) longjmp(reset_env, 1);
}

const uint8_t *internal_at(uint32_t a)
{
    assert(a >= BASE && a < BASE+sizeof flash);
    return flash + (a-BASE);
}
static uint8_t *writable(uint32_t a, uint32_t n)
{
    assert(!(a & 1) && n && n <= INT_PAGE);
    assert((a >= APP_BASE && a+n <= APP_BASE+APP_LIMIT) ||
           (a >= RECORD_A && a+n <= RECORD_B+INT_PAGE));
    return flash + (a-BASE);
}
int internal_erase(uint32_t a)
{
    assert(a % INT_PAGE == 0);
    memset(writable(a, INT_PAGE), 255, portion(INT_PAGE));
    checkpoint();
    return 1;
}
int internal_write(uint32_t a, const void *src, uint32_t n)
{
    const uint8_t *s = src;
    uint8_t *p = writable(a, n);
    if (a == APP_BASE && reject_write) { --reject_write; return 0; }
    for (uint32_t i = 0; i < n; i += 2) {
        uint8_t hi = i+1 < n ? s[i+1] : 255;
        if (s[i] == 255 && hi == 255) continue;
        assert(p[i] == 255 && p[i+1] == 255);
        p[i] = s[i];
        if (portion(2) == 2) p[i+1] = hi;
        checkpoint();
    }
    return 1;
}

static void range(uint32_t a, uint32_t n)
{
    assert(n && a < sizeof nor && n <= APP_LIMIT && a % SLOT_BACKUP + n <= APP_LIMIT);
}
int nor_init(void) { return online; }
int nor_erase(uint32_t a)
{
    range(a, NOR_SECTOR);
    assert(a % NOR_SECTOR == 0);
    memset(nor+a, 255, portion(NOR_SECTOR));
    checkpoint();
    return 1;
}
int nor_read(uint32_t a, uint8_t *dst, uint32_t n)
{
    range(a,n);
    memcpy(dst, nor+a, n);
    return online;
}
int nor_write(uint32_t a, const uint8_t *src, uint32_t n)
{
    range(a,n);
    assert(a % NOR_PAGE + n <= NOR_PAGE);
    for (uint32_t i=0; i<portion(n); ++i) {
        assert(nor[a+i] == 255);
        nor[a+i] = src[i];
    }
    checkpoint();
    return 1;
}

void screen(unsigned row, const char *text) { (void)row; (void)text; }
uint32_t millis(void) { return ticks++ / 10; }
int at_server(char ip[16]) { (void)ip; return 1; }
void at_ack(uint8_t link) { assert(link == 0); ++acked; }
int uart_pop(uint8_t *out)
{
    if (lost) return -1;
    if (at >= wire_len) return 0;
    *out = wire[at++];
    return 1;
}

static void append(const void *src, size_t n)
{
    assert(wire_len+n <= sizeof wire);
    memcpy(wire + wire_len, src, n);
    wire_len += n;
}

static void send_frames(const uint8_t *p, size_t n, size_t chunk)
{
    const char *hello = "\r\n0,CONNECT\r\n";
    wire_len = at = 0;
    append(hello, strlen(hello));
    while (n) {
        char head[32];
        size_t len = n < chunk ? n : chunk;
        int used = snprintf(head,sizeof head,"\r\n+IPD,0,%u:",(unsigned)len);
        append(head, (size_t)used);
        append(p, len);
        p += len;
        n -= len;
    }
}

static void init(const uint8_t *image)
{
    memcpy(flash,image,sizeof flash);
    memset(nor,0x5a,sizeof nor);
    lost = acked = reject_write = 0;
    online = 1;
    ticks = operations = cut = 0;
    at = wire_len = 0;
}

static void running(unsigned expected, int test)
{
    uint32_t v = 0;
    int trial = -1;
    assert(ota_running(&v,&trial) && v == expected && trial == test);
    assert(!memcmp(flash, factory_flash, 8192));
    assert(!memcmp(internal_at(KEY_BASE),factory_flash + (KEY_BASE-BASE),32));
}

static void exercise(int confirm, unsigned base)
{
    send_frames(base == 1 ? small : next_small,PACKET,117);
    assert(ota_session() == OTA_OK && acked == 1);
    assert(ota_boot() == BOOT_TRIAL);
    running(base+1,1);
    if (confirm) {
        assert(ota_confirm());
        assert(ota_boot() == BOOT_CURRENT);
        running(base+1,0);
    } else {
        assert(ota_boot() == BOOT_RESTORED);
        running(base,0);
    }
}

static void after_reset(unsigned base)
{
    cut = 0;
    BootAction a = ota_boot();
    assert(a != BOOT_STOP);
    if (a == BOOT_TRIAL) {
        running(base+1,1);
        assert(ota_confirm());
    }
    assert(ota_boot() == BOOT_CURRENT);
    uint32_t v = 0;
    int trial = -1;
    assert(ota_running(&v,&trial) && !trial && (v == base || v == base+1));
    running(v,0);
    assert(!memcmp(internal_at(APP_BASE),
                   v == 1 ? factory_flash + (APP_BASE-BASE) :
                   (v == 2 ? small : next_small) + MANIFEST, SMALL));
}

/* Test each phase including restoring the old image after an unconfirmed boot. */
static unsigned power_matrix(int confirm, unsigned base)
{
    init(base == 1 ? factory_flash : second_flash);
    exercise(confirm,base);
    unsigned count = operations;
    for (unsigned i=1; i<=count; ++i) {
        init(base == 1 ? factory_flash : second_flash);
        cut = i;
        if (setjmp(reset_env) == 0) {
            exercise(confirm,base);
            assert(0 && "cut not reached");
        }
        after_reset(base);
    }
    return count;
}

static void bad_inputs(void)
{
    uint8_t altered[PACKET];
    for (unsigned i=0; i<PACKET; ++i) {
        init(factory_flash);
        send_frames(small,i,53);
        append("\r\n0,CLOSED\r\n",12);
        assert(ota_session() != OTA_OK && !acked);
        assert(ota_boot() == BOOT_CURRENT);
        running(1,0);
        init(factory_flash);
        memcpy(altered,small,PACKET);
        altered[i] ^= 1;
        send_frames(altered,PACKET,257);
        append("\r\n0,CLOSED\r\n",12);
        assert(ota_session() != OTA_OK && !acked);
        assert(ota_boot() == BOOT_CURRENT);
        running(1,0);
    }
    printf("PASS %u truncated prefixes and %u single-bit mutations\n", PACKET, PACKET);

    const char *bad[] = {"+IPD,0,0:", "+IPD,0,45105:", "+IPD,0,100000:",
                         "+IPD,0,x:", "+IPD,0,1:A+IPD,1,4:OTA1", "+IPD,6,4:"};
    for (unsigned i=0; i<sizeof bad/sizeof *bad; ++i) {
        init(factory_flash);
        append(bad[i], strlen(bad[i]));
        assert(ota_session() != OTA_OK && !acked);
        assert(ota_boot() == BOOT_CURRENT);
    }
    init(factory_flash);
    send_frames(small,PACKET-1,15);
    assert(ota_session() == OTA_TIMEOUT);
    init(factory_flash);
    lost = 1;
    assert(ota_session() == OTA_UART);
    init(factory_flash);
    online = 0;
    assert(ota_session() == OTA_STORAGE && ota_boot() == BOOT_CURRENT);
    init(factory_flash);
    flash[KEY_BASE-BASE] ^= 1;
    assert(ota_boot() == BOOT_STOP);
    init(factory_flash);
    flash[RECORD_A-BASE+48] ^= 1;
    assert(ota_boot() == BOOT_STOP);
}

static void recovery(void)
{
    init(factory_flash);
    send_frames(small,PACKET,1);
    assert(ota_session() == OTA_OK);
    nor[33] ^= 1;
    assert(ota_boot() == BOOT_CURRENT);
    running(1,0);

    init(factory_flash);
    send_frames(small,PACKET,256);
    assert(ota_session() == OTA_OK);
    nor[SLOT_BACKUP+100] ^= 1;
    assert(ota_boot() == BOOT_CURRENT);
    running(1,0);

    init(factory_flash);
    send_frames(small,PACKET,3);
    assert(ota_session() == OTA_OK);
    reject_write = 1;
    assert(ota_boot() == BOOT_RESTORED);
    running(1,0);

    init(factory_flash);
    send_frames(small,PACKET,1024);
    assert(ota_session() == OTA_OK && ota_boot() == BOOT_TRIAL);
    nor[SLOT_BACKUP+100] ^= 1;
    assert(ota_boot() == BOOT_STOP);
    assert(!ota_confirm());

    init(factory_flash);
    exercise(1,1);
    memcpy(second_flash,flash,sizeof flash);
    send_frames(small,PACKET,256);
    assert(ota_session() == OTA_VERSION);
    send_frames(big,sizeof big,1460);
    assert(ota_session() == OTA_OK && ota_boot() == BOOT_TRIAL);
    running(3,1);
    assert(ota_confirm() && ota_boot() == BOOT_CURRENT);
    assert(!memcmp(internal_at(APP_BASE),big+MANIFEST,APP_LIMIT));
    running(3,0);
    send_frames(small,PACKET,256);
    assert(ota_session() == OTA_VERSION);
    puts("PASS malformed input, timeout, overrun, version order, full slot, write failure and rollback");
}

static size_t read_file(const char *path, uint8_t *buf, size_t max)
{
    FILE *f = fopen(path,"rb");
    assert(f);
    size_t n = fread(buf,1,max,f);
    assert(fgetc(f)==EOF && !ferror(f));
    fclose(f);
    return n;
}

int main(int argc, char **argv)
{
    assert(argc == 7);
    assert(read_file(argv[6],next_small,PACKET) == PACKET);
    assert(read_file(argv[1],factory_flash,sizeof flash) == sizeof flash);
    assert(read_file(argv[2],small,sizeof small) == sizeof small);
    assert(read_file(argv[3],big,sizeof big) == sizeof big);
    assert(read_file(argv[4],real_flash,sizeof flash) == sizeof flash);
    real_len = read_file(argv[5],real,sizeof real);
    init(real_flash);
    assert(ota_boot() == BOOT_CURRENT);
    running(1,0);
    send_frames(real,real_len,137);
    assert(ota_session() == OTA_OK && ota_boot() == BOOT_TRIAL);
    running(2,1);
    assert(ota_confirm() && ota_boot() == BOOT_CURRENT);
    running(2,0);
    puts("PASS GCC app bytes: confirmed 1 -> staged 2 -> trial 2 -> confirmed 2");
    bad_inputs();
    recovery();
    unsigned total = 0;
    for (unsigned base=1; base<=2; ++base) {
        for (torn = 0; torn <= 1; ++torn) {
            unsigned pass = power_matrix(1,base), fail = power_matrix(0,base);
            printf("PASS %u->%u %s cuts: confirm path %u, rollback path %u\n",
                   base,base+1,torn ? "partial" : "boundary",pass,fail);
            total += pass + fail;
        }
    }
    printf("PASS %u simulated power interruptions across both journal pages\n",total);
    return 0;
}
