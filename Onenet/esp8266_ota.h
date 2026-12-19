#ifndef ESP8266_MAINTENANCE_H
#define ESP8266_MAINTENANCE_H
#include <stdint.h>

uint32_t millis(void);
void wait_ms(uint32_t ms);
int at_server(char ip[16]);
void at_ack(uint8_t link);
void at_close(void);
int uart_pop(uint8_t *out); /* -1 = lost byte, 0 = empty, 1 = one byte */
#endif
