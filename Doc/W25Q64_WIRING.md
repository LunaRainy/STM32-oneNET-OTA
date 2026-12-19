# 接线与上电检查 / Wiring and bring-up

[中文](../README.md) · [English](../README.en.md)

目标为带 8 MHz 外部晶振的 STM32F103C8T6，64 KiB Flash、20 KiB SRAM。按实际模块引脚标识核对，断电改线。Use 3.3 V logic and a common ground. Check the board schematic and connector orientation before powering the circuit.

| STM32 / rail | 模块 / Peripheral | 用途 / Role |
|---|---|---|
| PB12 | W25Q64 CS# (1) | GPIO active-low select |
| PB14 | W25Q64 DO (2) | SPI2 MISO, floating input |
| 3.3 V | WP# (3), HOLD# (7) | Pull high for single SPI |
| GND | W25Q64 GND (4) | Common ground |
| PB15 | W25Q64 DI (5) | SPI2 MOSI |
| PB13 | W25Q64 CLK (6) | SPI2 SCK |
| 3.3 V | W25Q64 VCC (8) | Supply for the 3.3 V variant |
| PA2 / PA3 | ESP8266 RX / TX | USART2, 115200 8N1, cross TX/RX |
| PA9 / PA10 | Debug adapter RX / TX | USART1, 115200 8N1. RX on the adapter is sufficient for logs |
| PB3 / PB4 | OLED SCL / SDA | Software I²C, 7-bit 0x3C, open drain, pull up both to 3.3 V |
| PB11 | KEY3 to GND | Internal pull-up, active low |
| PA13 / PA14 | SWDIO / SWCLK | ST-Link. JTAG remapped off for OLED. SWD remains enabled |
| PC13 | Optional board LED | Driven low if boot cannot select a trusted image |

1. 检查 ESP8266 供电和使能，避免在模块配网时同时连接两路发送端。Verify that the ESP has a suitable supply and remains connected after reset. Provision it separately before connecting the MCU.
2. OLED 模块需有上拉电阻。若无显示，先看 USART1 的 Build 行。Check the OLED address and JTAG remap. The firmware uses a software bus with pull-ups.
3. SPI2 按 PCLK1 / 8 配置。PCLK1 为 36 MHz 时 SCK 约 4.5 MHz。仅接受 JEDEC EF 40 17，使用 4 KiB 扇区和 256 字节页。The code checks all three ID bytes and rejects other parts.
4. 确认 BOOT0 选择内部 Flash，使用软件启动 IWDG 的选项配置。Check the boot straps and use software-start watchdog mode. Do not change option bytes automatically.
5. ESP-AT 需支持 CIPMODE、CIPMUX、CIPRECVMODE、CIPDINFO、CIFSR、CIPSERVER、CIPSEND 和 CIPCLOSE。Confirm station IP and active receive mode before pushing. Never expose the maintenance port to the public internet.

[STM32F103x8/xB datasheet](https://www.st.com/resource/en/datasheet/stm32f103c8.pdf) · [W25Q64JV datasheet](https://media.digikey.com/pdf/Data%20Sheets/Winbond%20PDFs/W25Q64JV_RevK_3-10-21.pdf) · [ESP-AT reference](https://docs.espressif.com/projects/esp-at/en/release-v2.1.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html)
