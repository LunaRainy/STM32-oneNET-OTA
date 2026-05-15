# 🔥 STM32 + W25Q64 纯本地 OTA 升级方案

**100% 本地，不依赖任何云平台！**

```
PC (运行推送脚本)
  │ TCP 直推 (端口 5000)
  ▼
ESP8266 (WiFi TCP Server)
  │ UART (+IPD 数据)
  ▼
STM32F103 (解析 + 写入)
  │ SPI
  ▼
W25Q64 (存储固件)
  │
BootLoader (上电检测 → 拷贝 → 跳转)
  │
APP (显示 Version x.x)
```

---

## 🎯 测试流程（3步完成）

只需 3 步，就能看到 OLED 从 **Version 1.0** 变为 **Version 2.0**：

### Step 1: 首次烧录

用 ST-Link 烧入（**只做一次**）：
- `Bootloader.bin` → 0x08000000
- `app_v1.bin` → 0x08002000

上电验证 OLED 显示：

```
OTA v1.0 System
Temp: 25.0
Hum: 60%
```

### Step 2: 长按 KEY3 进入 OTA 模式

按住 KEY3 约 **2秒** 后松开：

OLED 显示：
```
WiFi Connecting...
```

WiFi 连接成功后显示：
```
OTA READY
IP: 192.168.x.x
Port: 5000
```

串口输出：
```
===== OTA TCP Server Start =====
   IP: 192.168.1.88:5000
   Run: python ota_push_simple.py firmware.bin 192.168.1.88
```

### Step 3: PC 推送新固件

在电脑上运行：

```bash
python tools/ota_push_simple.py app_v2.bin 192.168.1.88
```

推送过程：
```
📦 固件信息:
   路径: D:\app_v2.bin
   大小: 28672 字节 (28.00 KB)
   目标: 192.168.1.88:5000

🔌 正在连接 192.168.1.88:5000 ...
   ✅ 连接成功！

📤 正在推送固件...
   [████████████████████] 100% (28.0/28.0 KB) 456 KB/s

✅ 固件推送完成！共发送 28672 字节

🎉 OTA 推送完成！
```

OLED 变化过程：
```
OTA Receiving...  →  OTA Complete!  →  Reboot...
(正在写入W25Q64)     (写入完成)         (正在重启)
```

### Step 4: 验证升级成功

重启后 OLED 显示：

```
OTA v2.0 System
Temp: 25.0
Hum: 61%
```

**🎉 OTA 远程升级成功！**

---

## ⚙️ 关键代码设置

### APP 起始地址

Keil → Options for Target → Target → IROM1:
```
Start: 0x08002000
Size:  0xB000 (44KB)
```

### APP 中必须重定向中断向量表

main() 最开始：
```c
SCB->VTOR = FLASH_BASE | 0x2000;  // = 0x08002000
```

### BootLoader 地址

```
0x08000000 - 0x08001FFF  BootLoader (8KB)
0x08002000 - 0x0800CFFF  APP (44KB)
0x0800F800               OTA 升级标志位
```

---

## 🛠 文件说明

| 文件 | 说明 |
|------|------|
| `Main/main.c` | 主程序。上电连 WiFi + 云平台，长按 KEY3 进入本地 OTA |
| `Onenet/ota_tcp.c` | **核心实现**！TCP Server 接收固件 → 写入 W25Q64 → 重启 |
| `Onenet/ota_tcp.h` | TCP OTA 头文件 |
| `Onenet/esp8266_ota.c` | 云平台 OTA（备选，可保留） |
| `Bootloader/bootloader.c` | BootLoader：检测标志 → W25Q64→Flash 拷贝 → 跳转 |
| `tools/ota_push_simple.py` | PC 推送脚本 |
| `Onenet/onenet.c` | OneNET 数据处理 |

---

## 📋 操作方式对比

| 方式 | 触发方式 | 是否需云平台 | 适用场景 |
|------|---------|-------------|---------|
| **本地 OTA** ✅ | 长按 KEY3 | ❌ 完全不需要 | 开发测试、现场升级 |
| **云平台 OTA** | 云平台下发命令 | ✅ 需要 OneNET | 远程升级 |

---

## 🔌 硬件接线

| STM32 | ESP8266 |
|-------|---------|
| PA2(TX) | RXD |
| PA3(RX) | TXD |
| 3.3V | VCC, CH_PD |
| GND | GND |

| STM32 | W25Q64 |
|-------|--------|
| PB12 | CS |
| PB13 | SCK |
| PB14 | MISO/DO |
| PB15 | MOSI/DI |
| 3.3V | VCC |
| GND | GND |

| STM32 | KEY3 |
|-------|------|
| PB11 | 按键 → GND (上拉输入) |

---

## 🚨 常见问题

### 升级后死机 / HardFault
✅ 检查 `main()` 最开头是否有 `SCB->VTOR = FLASH_BASE | 0x2000;`  
✅ 检查 `Bootloader.c` 的 `OTA_APP_ADDR`（0x08002000）与 APP 编译地址一致

### 推送连接不上
✅ 确认电脑和设备在**同一个 WiFi** 下  
✅ 确认设备已进入 OTA 模式（OLED 显示 `OTA READY + IP`）  
✅ 检查防火墙是否阻止 5000 端口

### 长按 KEY3 无效
✅ KEY3 = PB11，按下为低电平（内部上拉）

---

## 🎉 总结

这是一个**真正工程级**的 OTA 方案：

1. **100% 本地** — 不依赖任何云平台，纯 TCP 直推
2. **一键触发** — 长按 KEY3，OLED 显示 IP，PC 推送即升级
3. **稳定可靠** — BootLoader + W25Q64 双保险，掉电不丢固件
4. **可保留云平台** — 数据上报保留，OTA 用本地方式
