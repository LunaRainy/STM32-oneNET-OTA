# STM32 局域网固件维护与回退

[English](README.en.md) · [升级协议与故障处理](Doc/OTA_README.md) · [硬件接线](Doc/W25Q64_WIRING.md) · [运行测试](Tests/run.py) · [构建流程](.github/workflows/ota.yml)

**面向实验室共用开发板和小批量测试终端的维护原型。** 设备已经装进外壳，能触碰维护键，却不方便每次拆机接 SWD。维护员在同一局域网内推送新固件，查看屏幕上的构建号，再按实体键确认。若程序卡死、重启或没有得到确认，设备在下一次启动时尝试恢复上一个已确认的镜像。

使用 STM32F103C8T6、ESP8266 AT、W25Q64 和 OLED。仓库保留历史名称与 OneNET 示例，当前升级路径使用本地 TCP。一次处理一块设备，无需云账户，没有批量调度服务。

> **迁移提示**　原版以连接断开作为升级结束标志。此版只接收带 48 字节头的 OTA1 包，并且需要新的 Bootloader 和出厂记录。第一次迁移必须通过 SWD 写入本地生成的出厂镜像。请先备份原机，勿向旧版监听端口发送 OTA1 包，也不要单独刷入 CI 的 app.bin。

## 1. 没有开发板也可以复现

需要 Python 3.10+、本机 GCC 和带 newlib-nano 的 Arm GNU Toolchain。Windows 在 PowerShell 中把下方的 python3 换成 python，确认 gcc、arm-none-eabi-gcc、arm-none-eabi-size 和 arm-none-eabi-objcopy 在 PATH 中。

~~~sh
# Ubuntu 24.04
sudo apt-get install -y --no-install-recommends python3 gcc libc6-dev gcc-arm-none-eabi binutils-arm-none-eabi libnewlib-arm-none-eabi
python3 -B Tests/run.py
~~~

这条命令会编译并链接两份 Cortex-M3 镜像，验证向量表，再运行 TCP 回环和主机端 C 测试。主机模型复用 [实际接收会话](Onenet/ota_tcp.c)、[字节解析器](Update/stream.c) 和 [升级决策](Update/ota.c)。外设由内存模型代替。TCP 回环验证 Python 客户端，与模拟 ESP 的 C 测试相互独立。测试夹具使用公开测试值，只在临时目录组装，不能用于设备配钥。

| 可复现检查 | 结果与范围 |
|---|---|
| Windows 本机构建，Arm GNU 14.2.Rel1，-Os | boot.bin 3,816 / 8,192 字节，app.bin 12,928 / 45,056 字节。工具链不同，大小可能变化 |
| 断流 | 1,073 字节的测试包，在 0 至 1,072 字节处断开，全部拒绝提交 |
| 数据变化 | 每个偏移单独翻转最低位一次，共 1,073 例。没有穷举全部位组合 |
| 断电模型 | 两个升级方向 × 两种中断方式 ×（609 个确认路径写点 + 1,166 个回退路径写点）= 7,100 次独立模拟 |
| 边界 | 1,025 字节奇数长度、44 KiB 满槽、过期版本、错误密钥、异常向量、串口溢出、写入失败、候选或备份损坏 |
| 真实构建产物 | 将同一个 ARM APP 的字节分别封装成构建 1、2，在主机模型中检查版本和确认流程。不同镜像的恢复另用合成夹具验证 |

测试在每次模拟持久化操作结束或写到前半段时打断，重新进入启动决策，核对版本、认证结果及应用字节。重复路径中的共同前缀会被分别计数。此结果不代表硬件经历了 7,100 次掉电。尚未实测电压跌落、Flash 寿命、无线吞吐、看门狗时间及整板启动。

## 2. 现场流程

~~~mermaid
flowchart TD
    A[已确认 APP] -->|持续按住 KEY3 两秒| B[备份当前 APP 并校验]
    B --> C[开启 TCP 5000]
    C --> D[长度解析与分块暂存]
    D -->|中断或校验失败| A
    D -->|候选与备份验证通过| E[提交待升级记录]
    E -->|复位| F[Bootloader 复核与复制]
    F -->|内部回读通过| G[标记试运行并启动 IWDG]
    G -->|10 秒内重新按键| H[确认并重启新版]
    G -->|超时或复位| I[验证并恢复旧版]
    I --> A
    F -->|无可信镜像可启动| J[停止跳转，保留 SWD]
~~~

### 第一次部署

1. 按 [接线表](Doc/W25Q64_WIRING.md) 接好硬件。先用 USB 串口单独给 ESP8266 做持久化配网，确认它重启后能自动连上隔离的维护网络，AT+CIFSR 能读到有效 STAIP。不要把 Wi-Fi 密码写入源文件。再将串口切回 MCU，避免两个 TX 同时驱动。
2. 自行保管每台设备的独立密钥。示例假设在仓库外已建好私有目录 ../private。以下命令不覆盖同名文件。factory.bin 内含密钥，只用于本地 SWD 首次部署或受控恢复，不能上传或发给其他设备。
3. 在仓库根目录执行以下命令。构建号为正整数，保存在经过认证的清单中。

~~~sh
python3 Tools/build.py
python3 Tools/ota.py keygen ../private/bench01.key
python3 Tools/ota.py factory build-out/boot.bin build-out/app.bin --key ../private/bench01.key --version 1 --out ../private/factory.bin
~~~

4. 确认目标芯片、原程序备份及地址后，使用 ST-Link 将私有的 65,536 字节 factory.bin 以 **0x08000000** 为起点烧录并校验。这个操作覆盖整片内部 Flash。复位后预期看到 Build 1 和 Confirmed。首次部署不会自动开启维护服务。

### 更新与验收

正常发布时先修改 APP 功能并重建。只验证维护流程时可复用现有 APP，版本号变化不代表业务代码有变化。

~~~sh
python3 Tools/build.py app
python3 Tools/ota.py pack build-out/app.bin --version 2 --key ../private/bench01.key --out build-out/bench01-v2.fw
python3 Tools/ota.py inspect build-out/bench01-v2.fw --key ../private/bench01.key
~~~

- 按住 KEY3 约 2 秒后松开。等屏幕出现 Ready TCP 5000 和 IP。备份和擦除在开启服务前完成。下例替换为屏幕上的地址。
- 执行推送命令。收件端使用设备自身的密钥验证，运行推送工具的维护电脑只需 .fw 文件。

~~~sh
python3 Tools/ota.py push build-out/bench01-v2.fw 192.168.1.88
~~~

- **STAGED 只表示待升级记录已提交。** 即使没有收到应答，设备也可能已经提交。先观察屏幕和 USART1 日志，不要立即重复推送。
- 首轮演示故意不按键。进入 Trial 后约 10 秒软件请求复位，预期回到 Build 1。若卡在进入窗口前，由已启动的独立看门狗兜底。再次发送相同构建 2，在 Trial 窗口松开并重新按 KEY3，预期显示 Confirmed，然后自动重启至 Build 2。
- 再推构建 2 应返回 E5。对每台设备记录编号、包的 SHA-256、原版本、目标版本、确认结果和时间。升级成功以重启后的版本与功能检查为准。

## 3. 存储布局

| 介质 | 起点 | 大小 | 用途 |
|---|---|---:|---|
| 内部 Flash | 0x08000000 | 8 KiB | Bootloader，仅首次或维修时由 SWD 更新 |
| 内部 Flash | 0x08002000 | 44 KiB | 唯一执行槽，向量表重定位到此处 |
| 内部 Flash | 0x0800D000 | 8 KiB | 保留 |
| 内部 Flash | 0x0800F000 | 1 KiB | 前 32 字节为设备密钥 |
| 内部 Flash | 0x0800F400 | 1 KiB | 保留 |
| 内部 Flash | 0x0800F800 / 0x0800FC00 | 各 1 KiB | 两页轮换记录，最后写提交半字 |
| W25Q64 | 0x000000 / 0x010000 | 各用 44 KiB | 候选镜像 / 本次升级前的已确认镜像 |

内部只有一个 APP 执行槽。外部两个区域均为原始镜像，不能直接执行。新版本确认后，旧备份不会自动变成永久恢复分区。下一次维护会重做备份。若已确认版本后来损坏且没有匹配的副本，需要 SWD 恢复。

## 4. 实现与约束

| 位置 | 关注点 |
|---|---|
| [Update/ota.c](Update/ota.c) | 双记录页、版本检查、HMAC-SHA256、向量和内部回读、回退决策 |
| [Bootloader/bootloader.c](Bootloader/bootloader.c) | 清中断、设置 VTOR、切换 MSP 和复位入口、试运行看门狗 |
| [BSP/bsp_spi_flash.c](BSP/bsp_spi_flash.c) | SPI2、JEDEC ID、页边界、写使能与忙等待上限、内部 Flash 写入白名单 |
| [Onenet/esp8266_ota.c](Onenet/esp8266_ota.c) | USART2 单生产者/单消费者环形队列、AT 命令、STAGED 应答 |
| [Main/main.c](Main/main.c) | 系统节拍、维护按键、显示、试运行确认 |
| [Tools/ota.py](Tools/ota.py) | 生成设备密钥、出厂镜像、封装、检查、定速推送 |
| [Tests/model.c](Tests/model.c) | 故障注入和启动后断言，使用内存代替真实 Flash |

- 版本只接受高于当前已确认版本的包。失败后可重试同一更高版本。版本字段和应用字节一起参与 HMAC，记录头再用 CRC32 检查写入完整性。
- 这是共享密钥的教学原型。TCP 无加密，包内容可见，STAGED 应答没有认证。实体键和时间窗限制维护入口，无法防止局域网干扰。密钥与 APP 位于同一 MCU，未配置硬件隔离、读保护或不可回退计数器。生产部署需要独立评审。
- 软件按完整包重传，不提供网络断点续传。复制阶段掉电后从头重新安装或恢复。回退只覆盖未确认的试运行，确认不代表所有业务都健康。
- 可使用 [Keil 启动工程](Bootloader%20Project.uvprojx) 和 [Keil 应用工程](Project/RVMDK（uv5）/BH-F103.uvprojx) 作为替代构建入口。已核对工程引用文件，实际验证的构建链为 ARM GCC。不要使用工程下载按钮替代出厂镜像部署。
- 旧版曾包含硬编码联网配置。新分支移除了这些值，历史提交依然存在。已有部署应轮换旧凭据。

更多细节见 [协议、记录格式与错误码](Doc/OTA_README.md)、[SHA-256 代码来源](Update/sha256/README.md) 和 [ESP-AT 命令参考](https://docs.espressif.com/projects/esp-at/en/release-v2.1.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html)。
