#ifndef UPDATE_OTA_H
#define UPDATE_OTA_H

#include <stdint.h>

/* STM32F103C8, little-endian. Both programs use this exact partition map. */
#define APP_BASE    0x08002000u
#define APP_LIMIT   (44u * 1024u)
#define KEY_BASE    0x0800f000u
#define RECORD_A    0x0800f800u
#define RECORD_B    0x0800fc00u
#define SLOT_NEW    0x00000u
#define SLOT_BACKUP 0x10000u
#define INT_PAGE    1024u
#define NOR_SECTOR  4096u
#define NOR_PAGE    256u
#define OTA_MAGIC   0x3141544fu /* OTA1 */
#define MANIFEST    48u
#define TAG_LEN     32u

typedef struct {
    uint32_t magic, target, version, length;
    uint8_t tag[TAG_LEN];
} OtaHeader;

typedef enum { BOOT_STOP, BOOT_CURRENT, BOOT_TRIAL, BOOT_RESTORED } BootAction;
typedef enum { OTA_OK, OTA_RECORD, OTA_AUTH, OTA_STORAGE, OTA_FORMAT,
               OTA_VERSION, OTA_UART, OTA_TIMEOUT, OTA_NETWORK } OtaResult;

/* Synchronous, single foreground owner. No flash access in ISRs. */
BootAction ota_boot(void);
int ota_running(uint32_t *version, int *trial);
int ota_confirm(void);
OtaResult ota_prepare(void);
OtaResult ota_accept_header(const OtaHeader *candidate);
OtaResult ota_commit(const OtaHeader *candidate);
#endif
