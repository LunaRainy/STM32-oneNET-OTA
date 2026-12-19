#include "stream.h"
#include "bsp_spi_flash.h"
#include <string.h>

enum { SCAN, LINK_ID, COMMA, SIZE, PAYLOAD };

void stream_reset(OtaStream *s)
{
    memset(s, 0, sizeof *s);
    s->link = 0xff;
}

static OtaResult consume(OtaStream *s, uint8_t b)
{
    if (s->count < MANIFEST) {
        ((uint8_t *)&s->header)[s->count++] = b;
        if (s->count == MANIFEST) {
            OtaResult rc = ota_accept_header(&s->header);
            if (rc != OTA_OK) return rc;
            if (s->left > s->header.length) return OTA_FORMAT;
        }
        return OTA_OK;
    }
    uint32_t index = s->count - MANIFEST;
    if (index >= s->header.length) return OTA_FORMAT;
    uint32_t pos = index % NOR_PAGE;
    s->page[pos] = b;
    ++s->count;
    if (pos + 1 == NOR_PAGE || index + 1 == s->header.length) {
        if (!nor_write(SLOT_NEW + index - pos, s->page, pos + 1)) return OTA_STORAGE;
    }
    if (index + 1 == s->header.length) s->complete = 1;
    return OTA_OK;
}

OtaResult stream_byte(OtaStream *s, uint8_t b)
{
    static const char ipd[] = "+IPD,";
    static const char closed[] = ",CLOSED";
    if (s->complete) return OTA_FORMAT;
    switch (s->state) {
    case SCAN:
        /* AT notifications are text only outside a length-delimited payload. */
        s->close_prefix = b == closed[s->close_prefix] ? s->close_prefix+1 : b == ',';
        if (s->close_prefix == sizeof closed-1) return OTA_NETWORK;
        s->prefix = b == ipd[s->prefix] ? s->prefix+1 : b == '+';
        if (s->prefix == sizeof ipd-1) {
            s->prefix = s->close_prefix = 0;
            s->state = LINK_ID;
        }
        break;
    case LINK_ID:
        if (b < '0' || b > '4') return OTA_FORMAT;
        if (s->link != 0xff && s->link != b-'0') return OTA_NETWORK;
        s->link = b-'0';
        s->state = COMMA;
        break;
    case COMMA:
        if (b != ',') return OTA_FORMAT;
        s->digits = 0;
        s->left = 0;
        s->state = SIZE;
        break;
    case SIZE:
        if (b == ':') {
            if (!s->left || s->left > MANIFEST + APP_LIMIT - s->count) return OTA_FORMAT;
            if (s->count >= MANIFEST && s->left > MANIFEST + s->header.length - s->count)
                return OTA_FORMAT;
            s->state = PAYLOAD;
        } else {
            if (b < '0' || b > '9' || ++s->digits > 5) return OTA_FORMAT;
            s->left = s->left * 10u + b-'0';
        }
        break;
    case PAYLOAD:
        if (!--s->left) s->state = SCAN;
        return consume(s, b);
    default:
        return OTA_FORMAT;
    }
    return OTA_OK;
}
