#ifndef OTA_STREAM_H
#define OTA_STREAM_H
#include "ota.h"

typedef struct {
    OtaHeader header;
    uint8_t page[NOR_PAGE];
    uint32_t count, left;
    uint8_t state, prefix, close_prefix, link, digits, complete;
} OtaStream;

void stream_reset(OtaStream *s);
/* Stop feeding after any error or completion. Only ota_commit publishes a record. */
OtaResult stream_byte(OtaStream *s, uint8_t b);
#endif
