#include "ota_tcp.h"
#include "esp8266_ota.h"
#include "stream.h"

static OtaStream stream;

OtaResult ota_session(void)
{
    char ip[16];
    screen(0, "Backing up");
    OtaResult rc = ota_prepare();
    if (rc != OTA_OK) return rc;

    stream_reset(&stream);
    screen(0, "Starting WiFi");
    if (!at_server(ip)) return OTA_NETWORK;
    screen(0, "Ready TCP 5000");
    screen(1, ip);
    uint32_t opened = millis(), last = opened;
    while (!stream.complete) {
        uint8_t b;
        int got = uart_pop(&b);
        if (got < 0) return OTA_UART;
        uint32_t now = millis();
        if (now-opened >= 90000 || (stream.count && now-last >= 5000)) return OTA_TIMEOUT;
        if (!got) continue;
        last = now;
        rc = stream_byte(&stream, b);
        if (rc != OTA_OK) return rc;
    }
    screen(0, "Verifying");
    rc = ota_commit(&stream.header);
    if (rc == OTA_OK) at_ack(stream.link);
    return rc;
}
