#include "ota.h"
#include "bsp_spi_flash.h"
#include "sha256/sha256.h"
#include <stddef.h>
#include <string.h>

#define COMMIT_MARK  0xa55au
#define TRIAL_MARK   0x1357u
#define CONFIRM_MARK 0x2468u
#define BLANK        0xffffu

/* Header + CRC are immutable. Each transition programs a fresh halfword.
 * The previously confirmed page is never erased during this transaction. */
typedef struct {
    OtaHeader image;
    uint32_t crc;
    uint16_t commit, tried, confirmed, canceled;
} Record;
typedef char CheckHeader[sizeof(OtaHeader) == MANIFEST ? 1 : -1];
typedef char CheckRecord[offsetof(Record, confirmed) == 56 ? 1 : -1];

static uint32_t checksum(const OtaHeader *h)
{
    const uint8_t *p = (const uint8_t *)h;
    uint32_t crc = 0xffffffffu;
    for (unsigned i = 0; i < MANIFEST; ++i) {
        crc ^= p[i];
        for (unsigned j = 0; j < 8; ++j)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
    }
    return ~crc;
}

static int well_formed(const OtaHeader *h)
{
    return h->magic == OTA_MAGIC && h->target == APP_BASE &&
           h->version != 0 && h->length >= 256 && h->length <= APP_LIMIT;
}

static int load(uint32_t page, Record *r)
{
    memcpy(r, internal_at(page), sizeof *r);
    return r->commit == COMMIT_MARK && r->canceled == BLANK && well_formed(&r->image) &&
           r->crc == checksum(&r->image);
}

static uint32_t other(uint32_t page)
{
    return page == RECORD_A ? RECORD_B : RECORD_A;
}

static uint32_t active(Record *stable)
{
    Record b;
    int a_ok = load(RECORD_A, stable) && stable->confirmed == CONFIRM_MARK;
    if (load(RECORD_B, &b) && b.confirmed == CONFIRM_MARK &&
        (!a_ok || b.image.version > stable->image.version)) {
        *stable = b;
        return RECORD_B;
    }
    return a_ok ? RECORD_A : 0;
}

static int pending(uint32_t page, const Record *stable, Record *next)
{
    return load(other(page), next) && next->confirmed != CONFIRM_MARK &&
           next->image.version > stable->image.version;
}

static int vectors(const uint8_t *data, uint32_t length)
{
    uint32_t sp, pc;
    memcpy(&sp, data, 4);
    memcpy(&pc, data + 4, 4);
    return sp > 0x20000000u && sp <= 0x20005000u && !(sp & 7u) &&
           (pc & 1u) && pc >= APP_BASE + 236u && pc < APP_BASE + length;
}

/* RFC 2104, fixed 32-byte provisioned key, SHA-256 block size 64. */
static void start_hash(SHA256_CTX *ctx, const uint8_t *key, uint8_t pad)
{
    uint8_t block[64];
    memset(block, pad, sizeof block);
    for (unsigned i = 0; i < TAG_LEN; ++i) block[i] ^= key[i];
    sha256_init(ctx);
    sha256_update(ctx, block, sizeof block);
}

/* Hash exactly the advertised bytes, including a possible odd final byte.
 * APP_BASE denotes internal flash. Other input locations are external slots. */
static int verify(const OtaHeader *h, uint32_t source)
{
    uint8_t buf[NOR_PAGE], digest[TAG_LEN];
    SHA256_CTX ctx;
    const uint8_t *key = internal_at(KEY_BASE);
    uint8_t diff = 0, any = 0, all = 255;
    for (unsigned i = 0; i < TAG_LEN; ++i) {
        any |= key[i];
        all &= key[i];
    }
    if (!any || all == 255 || !well_formed(h)) return 0;
    start_hash(&ctx, key, 0x36);
    sha256_update(&ctx, (const uint8_t *)h, 16);
    for (uint32_t off = 0; off < h->length; off += NOR_PAGE) {
        uint32_t n = h->length - off;
        if (n > NOR_PAGE) n = NOR_PAGE;
        if (source == APP_BASE) memcpy(buf, internal_at(source + off), n);
        else if (!nor_read(source + off, buf, n)) return 0;
        if (!off && !vectors(buf, h->length)) return 0;
        sha256_update(&ctx, buf, n);
    }
    sha256_final(&ctx, digest);
    start_hash(&ctx, key, 0x5c);
    sha256_update(&ctx, digest, sizeof digest);
    sha256_final(&ctx, digest);
    for (unsigned i = 0; i < TAG_LEN; ++i) diff |= h->tag[i] ^ digest[i];
    return diff == 0;
}

static int mark(uint32_t addr, uint16_t value)
{
    return internal_write(addr, &value, 2) &&
           memcmp(internal_at(addr), &value, 2) == 0;
}

OtaResult ota_prepare(void)
{
    Record current;
    uint32_t page = active(&current);
    if (!page) return OTA_RECORD;
    if (!verify(&current.image, APP_BASE)) return OTA_AUTH;
    if (!nor_init() || !internal_erase(other(page))) return OTA_STORAGE;
    for (uint32_t i = 0; i < APP_LIMIT; i += NOR_SECTOR) {
        if (!nor_erase(SLOT_NEW + i)) return OTA_STORAGE;
        if (i < current.image.length && !nor_erase(SLOT_BACKUP + i)) return OTA_STORAGE;
    }
    for (uint32_t i = 0; i < current.image.length; i += NOR_PAGE) {
        uint32_t n = current.image.length - i;
        if (n > NOR_PAGE) n = NOR_PAGE;
        if (!nor_write(SLOT_BACKUP + i, internal_at(APP_BASE + i), n)) return OTA_STORAGE;
    }
    return verify(&current.image, SLOT_BACKUP) ? OTA_OK : OTA_AUTH;
}

OtaResult ota_accept_header(const OtaHeader *h)
{
    Record current;
    if (!well_formed(h)) return OTA_FORMAT;
    if (!active(&current)) return OTA_RECORD;
    return h->version > current.image.version ? OTA_OK : OTA_VERSION;
}

OtaResult ota_commit(const OtaHeader *h)
{
    Record r, current;
    OtaResult rc = ota_accept_header(h);
    if (rc != OTA_OK) return rc;
    uint32_t page = active(&current);
    if (!page) return OTA_RECORD;
    page = other(page);
    if (!verify(h, SLOT_NEW) || !verify(&current.image, SLOT_BACKUP)) return OTA_AUTH;
    memset(&r, 0xff, sizeof r);
    r.image = *h;
    r.crc = checksum(h);
    if (memcmp(internal_at(page + offsetof(Record, commit)), &r.commit, 8) ||
        !internal_write(page, &r, offsetof(Record, commit)) ||
        memcmp(internal_at(page), &r, offsetof(Record, commit)) ||
        !mark(page + offsetof(Record, commit), COMMIT_MARK)) return OTA_STORAGE;
    return OTA_OK;
}

/* Re-entry is safe after an interrupted erase, write, or read-back. */
static int install(const OtaHeader *h, uint32_t slot)
{
    uint8_t block[NOR_PAGE];
    for (uint32_t off = 0; off < APP_LIMIT; off += INT_PAGE)
        if (!internal_erase(APP_BASE + off)) return 0;
    for (uint32_t off = 0; off < h->length; off += NOR_PAGE) {
        uint32_t n = h->length - off;
        if (n > NOR_PAGE) n = NOR_PAGE;
        if (!nor_read(slot + off, block, n) ||
            !internal_write(APP_BASE + off, block, n)) return 0;
    }
    return verify(h, APP_BASE);
}

BootAction ota_boot(void)
{
    Record current, next;
    uint32_t page = active(&current);
    if (!page) return BOOT_STOP;
    uint32_t cancel = other(page) + offsetof(Record, canceled);
    int fresh = pending(page, &current, &next);
    if (fresh && next.tried != BLANK) {
        /* Reset before confirmation, including a torn trial marker. */
        if (!mark(cancel, 0)) return BOOT_STOP;
        fresh = 0;
    }
    if (!fresh && verify(&current.image, APP_BASE)) return BOOT_CURRENT;
    if (!nor_init() || !verify(&current.image, SLOT_BACKUP))
        return verify(&current.image, APP_BASE) ? BOOT_CURRENT : BOOT_STOP;

    if (fresh) {
        if (verify(&next.image, SLOT_NEW) && install(&next.image, SLOT_NEW) &&
            mark(other(page) + offsetof(Record, tried), TRIAL_MARK))
            return BOOT_TRIAL;
        /* A rejected candidate must not trigger a loop on subsequent boots. */
        if (!mark(cancel, 0)) return BOOT_STOP;
        if (verify(&current.image, APP_BASE)) return BOOT_CURRENT;
    }
    return install(&current.image, SLOT_BACKUP) ? BOOT_RESTORED : BOOT_STOP;
}

int ota_running(uint32_t *version, int *trial)
{
    Record current, next;
    uint32_t page = active(&current);
    if (!page) return 0;
    if (pending(page, &current, &next) && next.tried == TRIAL_MARK) {
        if (!verify(&next.image, APP_BASE)) return 0;
        *trial = 1;
        *version = next.image.version;
    } else {
        if (!verify(&current.image, APP_BASE)) return 0;
        *trial = 0;
        *version = current.image.version;
    }
    return 1;
}

int ota_confirm(void)
{
    Record current, next;
    uint32_t page = active(&current);
    return page && pending(page, &current, &next) && next.tried == TRIAL_MARK &&
           verify(&next.image, APP_BASE) &&
           mark(other(page) + offsetof(Record, confirmed), CONFIRM_MARK);
}
