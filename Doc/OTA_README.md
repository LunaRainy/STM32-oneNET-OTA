# OTA1 协议与断电恢复 / Wire format and recovery

[中文首页](../README.md) · [English overview](../README.en.md) · [C definitions](../Update/ota.h) · [Python encoder](../Tools/ota.py)

## 1. 传输 / Transport

PC → TCP port 5000 → ESP8266 → USART2 115200 8N1 → W25Q64. The PC sends one binary OTA1 package per maintenance window. ESP-AT uses multiple links, active receive, and no remote address fields. It wraps bytes as +IPD,&lt;link&gt;,&lt;length&gt;:&lt;bytes&gt;. Only one link may contribute data.

单个维护窗口只处理一个包。PC 发的是 OTA1，+IPD 由模块生成。解析器按声明长度消费数据，允许一个包跨多个 +IPD、头部被拆分、正文出现零字节或文本 CLOSED。首个链路号绑定会话。连接在收到完整包前关闭会失败。同一个 +IPD 内超出声明长度会被拒绝，收到完整包后不再解析后续帧。连接关闭从来不是提交条件。

The advertised length defines the end of the package. Surplus bytes in the same +IPD frame are rejected. Once the package is complete later frames are ignored. The parser treats zero bytes and AT-looking strings as ordinary payload. An early close never commits an image.

| 参数 / Parameter | 当前值 / Behavior |
|---|---|
| 接收缓冲 / RX ring | 2,048 bytes allocated, 2,047 usable, plus one 256-byte page |
| 维护窗口 / Session | 90 seconds from readiness, including transfer |
| 字节空闲 / Idle | After first payload byte, 5 seconds without UART input |
| 发送节奏 / Pacing | Up to 256 bytes per send, 40 ms pause. Approximate configured ceiling 6,400 B/s, not measured throughput |
| 应答 / Response | STAGED followed by LF, seven bytes, sent only after journal commit |

## 2. 包格式 / Package format

所有整数为小端无符号数。包不包含密钥、引导程序或记录页。The device key never travels in the OTA package.

| Offset | Bytes | 字段 / Field |
|---:|---:|---|
| 0 | 4 | ASCII OTA1, hex 4F 54 41 31 |
| 4 | 4 | APP start 0x08002000 |
| 8 | 4 | Build number, 1…4294967295, greater than the latest confirmed build |
| 12 | 4 | N, application byte count, 256…45056 |
| 16 | 32 | HMAC-SHA256 with the device key over bytes [0,16) followed by [48,48+N) |
| 48 | N | Raw little-endian ARM image, no padding in the authenticated message |

MSP 必须 8 字节对齐，位于 (0x20000000, 0x20005000]，允许空栈指向 SRAM 末端后一字节。复位向量最低位必须为 1，且入口在所声明镜像的 236 字节向量表之后。目标地址相同不代表外设和硬件版本一定兼容，发布前仍需核对设备型号。

The initial stack pointer must be aligned to 8 bytes and within the stated SRAM interval. The reset vector must select Thumb state and fall after the 59-entry table, within the image. The load address alone does not establish hardware compatibility.

## 3. 记录页 / Record journal

| Offset | Bytes | 含义 / Meaning |
|---:|---:|---|
| 0 | 48 | Copy of the authenticated header |
| 48 | 4 | CRC32 of those 48 bytes, same representation as Python zlib.crc32 |
| 52 | 2 | 0xA55A commits a prepared record |
| 54 | 2 | 0x1357 records a trial attempt before the jump |
| 56 | 2 | 0x2468 confirms a build |
| 58 | 2 | Any non-erased value cancels the record |
| 60…1023 | 964 | Reserved, erased |

每个标志独占一个半字，初始均为 0xFFFF。出厂 A 页预置提交和确认，B 页留空。两页都确认时取版本较大的有效记录。更新只擦另一页。先写头与校验，回读成功后才写提交标志。独立的取消标志用于区分“从未试过”和“试过后已回退”，即使两个版本的 APP 内容相同也能正确识别。

Each marker is written into a fresh halfword. Page A starts confirmed. The highest valid confirmed build is active. Erase only the other page, write its header and CRC, read them back, then commit. Cancellation also disambiguates a rollback when two different builds carry identical app bytes.

| 中断位置 / Interruption | 重启策略 / Policy |
|---|---|
| 备份、传输或未完整提交 / Backup, receive or incomplete commit | 继续已确认版本 / Keep verified current app |
| 复制中、试运行标志仍为空 / Copy interrupted before trial marker | 复核两份外部镜像，重新从头复制 / Reverify both slots and restart installation |
| 试运行标志已写或部分写、未确认 / Attempt marked or torn, unconfirmed | 取消候选，必要时恢复并回读旧镜像 / Cancel and restore previous bytes if needed |
| 确认完整写入 / Confirmation complete | 选择新记录并验证内部 APP / Select new record and verify internal app |
| 无可信内部镜像且无有效备份 / No trusted internal image or matching backup | 停止跳转，PC13 拉低，使用 SWD / Halt with PC13 low and use SWD |

## 4. 排障 / Diagnostics

| OLED | 诊断 / Check |
|---|---|
| E1 | 记录页不可用，检查出厂烧录 / No usable confirmed record, check factory provisioning |
| E2 | 镜像认证、向量或备份校验失败 / Inspect the package with the device key and check slot read-back |
| E3 | 存储操作失败 / Check JEDEC ID EF 40 17, wiring, write enable and internal protection |
| E4 | 格式、目标地址或长度不合法 / Check header, load address and lengths |
| E5 | 构建号未递增 / Use a build greater than the confirmed one |
| E6 | UART 字节丢失 / Check serial settings and ring overflow |
| E7 | 等待或接收超时 / Re-enter maintenance and resend the whole package |
| E8 | AT 指令、断流或链路冲突 / Check ESP-AT support, IP, early close and competing clients |

If the device never reaches the app, the OLED cannot display an application error. Inspect PC13 and the journal with SWD. Keep private flash dumps out of tickets and logs.

无显示时先区分 Bootloader 停止跳转、OLED 接线错误和串口异常。排查时不要在公开日志中附带整片 Flash 导出文件。

## 5. 验收记录 / Bench log

| Device ID | Old build | Package SHA-256 | New build | Test case | Expected | Measured after reset | Evidence |
|---|---|---|---|---|---|---|---|
| TBD | 1 | TBD | 2 | No key press | Build 1 | Pending | USART1 + OLED |
| TBD | 1 | TBD | 2 | Confirm trial | Build 2 | Pending | USART1 + OLED |
| TBD | 2 | TBD | 2 | Replay confirmed version | E5, Build 2 | Pending | USART1 + OLED |

参考 / References · [STM32F10xxx Flash programming](https://www.st.com/resource/en/programming_manual/pm0075-stm32f10xxx-standard-peripheral-libraries.pdf) · [HMAC](https://www.rfc-editor.org/rfc/rfc2104.html) · [ESP-AT](https://docs.espressif.com/projects/esp-at/en/release-v2.1.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html)
