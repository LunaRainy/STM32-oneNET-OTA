#include "stm32f10x.h"
#include "esp8266_ota.h"
#include "bsp_usart.h"
#include <string.h>

/* Single producer (USART2) / single consumer (foreground). Never clear a
 * shared receive array while the interrupt might be appending to it. */
#define RING 2048u
static volatile uint8_t rx[RING], lost;
static volatile uint16_t head, tail;
volatile uint32_t ota_ms;

uint32_t millis(void) { return ota_ms; }
void wait_ms(uint32_t ms)
{
    uint32_t start = millis();
    while (millis() - start < ms) __WFI();
}

void USART2_IRQHandler(void)
{
    uint32_t sr = USART2->SR;
    uint8_t byte = USART2->DR; /* SR then DR also acknowledges overrun */
    if (sr & (USART_SR_ORE | USART_SR_NE | USART_SR_FE | USART_SR_PE)) lost = 1;
    if (sr & USART_SR_RXNE) {
        uint16_t next = (head + 1u) % RING;
        if (next == tail) { lost = 1; return; }
        rx[head] = byte;
        head = next;
    }
}

int uart_pop(uint8_t *out)
{
    if (lost) return -1;
    if (tail == head) return 0;
    *out = rx[tail];
    tail = (tail + 1u) % RING;
    return 1;
}

static int send_text(const char *cmd)
{
    while (*cmd) {
        uint32_t start = millis();
        while (!(USART2->SR & USART_SR_TXE))
            if (millis() - start >= 100) return 0;
        USART2->DR = (uint8_t)*cmd++;
    }
    return 1;
}

static char reply[384];

static int command(const char *cmd, const char *match)
{
    uint32_t start = millis();
    unsigned n = 0;
    if (!send_text(cmd)) return 0;
    while (millis() - start < 2500 && n+1 < sizeof reply) {
        uint8_t b;
        int got = uart_pop(&b);
        if (got < 0) return 0;
        if (got) {
            reply[n++] = (char)b;
            reply[n] = 0;
            if (strstr(reply, match)) return 1;
            if (strstr(reply, "ERROR\r\n") || strstr(reply, "FAIL\r\n")) return 0;
        }
    }
    return 0;
}

static int ok(const char *cmd) { return command(cmd, "OK\r\n"); }

int at_server(char ip[16])
{
    /* Provision Wi-Fi directly on ESP-AT first. Credentials never enter the MCU. */
    NVIC_DisableIRQ(USART2_IRQn);
    tail = head;
    lost = 0;
    NVIC_EnableIRQ(USART2_IRQn);
    if (!ok("AT\r\n") || !ok("ATE0\r\n")) return 0;
    (void)ok("AT+CIPSERVER=0\r\n");
    if (!ok("AT+CIPMODE=0\r\n") || !ok("AT+CIPMUX=1\r\n") ||
        !ok("AT+CIPRECVMODE=0\r\n") || !ok("AT+CIPDINFO=0\r\n") || !ok("AT+CIFSR\r\n")) return 0;
    const char *p = strstr(reply, "STAIP,\"");
    if (!p) return 0;
    p += 7;
    unsigned n = 0;
    while (n < 15 && (p[n] == '.' || (p[n] >= '0' && p[n] <= '9'))) {
        ip[n] = p[n];
        ++n;
    }
    ip[n] = 0;
    if (!n || p[n] != '"' || !strcmp(ip, "0.0.0.0")) return 0;
    return ok("AT+CIPSERVER=1,5000\r\n");
}

void at_ack(uint8_t link)
{
    char cmd[] = "AT+CIPSEND=0,7\r\n";
    cmd[11] = '0' + link;
    if (command(cmd, ">")) (void)command("STAGED\n", "SEND OK\r\n");
}

void at_close(void)
{
    (void)ok("AT+CIPCLOSE=5\r\n");
    (void)ok("AT+CIPSERVER=0\r\n");
}
