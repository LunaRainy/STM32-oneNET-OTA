# STM32 field firmware updates with trial boot and rollback

[中文](README.md) · [Protocol and recovery](Doc/OTA_README.md) · [Wiring](Doc/W25Q64_WIRING.md) · [Run tests](Tests/run.py) · [CI](.github/workflows/ota.yml)

**A maintenance prototype for shared lab boards and small runs of test equipment.** An enclosure may leave a service button accessible while making the SWD connector difficult to reach. A technician sends a package over the local network, checks the build number on the device and presses the button to accept the trial. If the application hangs, restarts or goes unconfirmed, the next boot attempts to restore the previous confirmed image.

The hardware is an STM32F103C8T6, ESP8266 running AT firmware, W25Q64 and OLED. The repository retains its historical name and inactive OneNET examples. The current path uses local TCP, one device at a time, with no cloud account or fleet scheduler.

> **Migration**　The old firmware treated a disconnected sender as an end-of-image signal. This revision expects a 48-byte OTA1 header and new boot metadata. Initial migration requires SWD and a locally generated factory image. Back up the target first. Never push OTA1 to a legacy server or flash the standalone app.bin from CI as a factory installation.

## 1. Reproduce without a board

Use Python 3.10+, host GCC and an Arm GNU Toolchain including newlib-nano. On Windows, replace python3 with python and put gcc, arm-none-eabi-gcc, arm-none-eabi-size and arm-none-eabi-objcopy on PATH.

~~~sh
# Ubuntu 24.04
sudo apt-get install -y --no-install-recommends python3 gcc libc6-dev gcc-arm-none-eabi binutils-arm-none-eabi libnewlib-arm-none-eabi
python3 -B Tests/run.py
~~~

The runner builds and links two Cortex-M3 images, checks the vectors and runs a TCP loopback test plus a native C flash model. The model uses the [device session](Onenet/ota_tcp.c), [stream parser](Update/stream.c) and [boot policy](Update/ota.c) with simulated peripherals. TCP loopback tests the Python sender separately. The fixture key is public test data, confined to temporary samples. Never provision hardware with it.

| Check | Result and scope |
|---|---|
| Local Windows build, Arm GNU 14.2.Rel1, -Os | boot.bin 3,816 / 8,192 bytes and app.bin 12,928 / 45,056 bytes. Sizes vary by toolchain |
| Disconnection | All 1,073 incomplete prefixes of a 1,073-byte package were rejected |
| Byte changes | 1,073 cases, flipping the low bit once at each offset. Other bit combinations are outside this sweep |
| Power interruption | Two journal directions × two interruption models × (609 confirmation-path operations + 1,166 rollback-path operations) = 7,100 independent simulations |
| Boundaries | 1,025-byte odd image, full 44 KiB slot, stale versions, wrong key, invalid vectors, UART overflow, write failure, corrupted candidate or backup |
| Actual build output | The same GCC app bytes were packaged as builds 1 and 2 to exercise the version transition in the native model. Distinct synthetic payloads exercise restoration |

Each simulation interrupts one persistent operation at completion or after its first half, re-enters the boot policy and checks version, authentication and image bytes. Paths share prefixes and those executions count separately. These are simulations. Voltage transients, flash endurance, radio throughput, watchdog timing and actual board startup remain unmeasured.

## 2. Maintenance sequence

~~~mermaid
flowchart TD
    A[Confirmed app] -->|Hold KEY3 for two seconds| B[Back up and verify]
    B --> C[Listen on TCP 5000]
    C --> D[Parse lengths and stage pages]
    D -->|Short or invalid| A
    D -->|Both slots verified| E[Commit pending record]
    E -->|Reset| F[Verify and copy in bootloader]
    F -->|Internal image verified| G[Mark trial and arm IWDG]
    G -->|New press within 10 seconds| H[Confirm and reboot]
    G -->|Timeout or reset| I[Validate and restore previous build]
    I --> A
    F -->|No trustworthy image| J[Stop and retain SWD access]
~~~

### First installation

1. Follow the [wiring guide](Doc/W25Q64_WIRING.md). Use a separate USB serial adapter to provision persistent station credentials on the ESP8266. After a restart, confirm it rejoins an isolated maintenance LAN and AT+CIFSR reports a valid STAIP. Reconnect it to the MCU without two TX outputs driving the same line. Keep Wi-Fi credentials out of the source tree.
2. Create a private directory outside this repository, such as ../private. Keep a different key for each board. Output files are created exclusively. The private factory.bin contains the device key. Never upload it or share it across devices.
3. Run the following from the repository root. The authenticated manifest carries a positive integer build number.

~~~sh
python3 Tools/build.py
python3 Tools/ota.py keygen ../private/bench01.key
python3 Tools/ota.py factory build-out/boot.bin build-out/app.bin --key ../private/bench01.key --version 1 --out ../private/factory.bin
~~~

4. Check the chip, backup and destination address. Program the 65,536-byte private factory.bin at **0x08000000** with ST-Link and verify the result. This replaces the entire internal flash. After reset, expect Build 1 and Confirmed. The service is closed at startup.

### Publish and accept an update

Change the application before rebuilding for a real release. You can reuse identical bytes to demonstrate the workflow. A new build number alone does not imply new application behavior.

~~~sh
python3 Tools/build.py app
python3 Tools/ota.py pack build-out/app.bin --version 2 --key ../private/bench01.key --out build-out/bench01-v2.fw
python3 Tools/ota.py inspect build-out/bench01-v2.fw --key ../private/bench01.key
~~~

Hold KEY3 for about two seconds, then release. Wait for Ready TCP 5000 and the IP address. Backup and erasure happen before the server opens. Replace the example address with the displayed address. The sender needs the .fw file only.

~~~sh
python3 Tools/ota.py push build-out/bench01-v2.fw 192.168.1.88
~~~

- **STAGED means the pending record was written.** A missing reply can also occur after commit. Check the display and USART1 before retrying.
- First demonstrate rollback. Leave the board untouched during Trial. After about 10 seconds the app requests a reset and the board should return to Build 1. A hung trial has a separate independent watchdog deadline.
- Resend build 2. Release the key and press it again within the trial window. Expect Confirmed and an automatic restart into Build 2. Sending build 2 again should show E5.
- Log the board ID, package SHA-256, previous build, target build, time and confirmation outcome. Treat a post-reboot build check and functional smoke test as the acceptance criteria.

## 3. Storage map

| Medium | Start | Size | Role |
|---|---|---:|---|
| Internal | 0x08000000 | 8 KiB | Bootloader, provisioned via SWD |
| Internal | 0x08002000 | 44 KiB | Single executable app slot and vector table |
| Internal | 0x0800D000 | 8 KiB | Reserved |
| Internal | 0x0800F000 | 1 KiB | First 32 bytes hold the device key |
| Internal | 0x0800F400 | 1 KiB | Reserved |
| Internal | 0x0800F800 / 0x0800FC00 | 1 KiB each | Alternating records with a last-written commit halfword |
| W25Q64 | 0x000000 / 0x010000 | 44 KiB used per slot | Raw candidate and previous confirmed image |

The MCU runs only the internal image. Neither external slot executes in place. Backup protects the current transaction. The next service operation replaces it. If a confirmed application later becomes corrupt and no matching copy exists, recover through SWD.

## 4. Implementation and limits

| Source | Responsibility |
|---|---|
| [Update/ota.c](Update/ota.c) | Journal selection, version, HMAC-SHA256, vector and read-back checks, recovery |
| [Bootloader/bootloader.c](Bootloader/bootloader.c) | Interrupt cleanup, VTOR, MSP and reset entry, trial watchdog |
| [BSP/bsp_spi_flash.c](BSP/bsp_spi_flash.c) | SPI2, JEDEC ID, page geometry, write enable and bounded waits, internal write ranges |
| [Onenet/esp8266_ota.c](Onenet/esp8266_ota.c) | Single-producer/single-consumer USART2 ring, AT commands and acknowledgement |
| [Main/main.c](Main/main.c) | Tick, physical entry, OLED and trial confirmation |
| [Tools/ota.py](Tools/ota.py) | Key creation, factory image assembly, packaging, inspection and paced delivery |
| [Tests/model.c](Tests/model.c) | Fault injection and post-reset assertions |

The candidate build must exceed the currently confirmed one. A failed higher build can be retried. HMAC covers metadata and app bytes. CRC32 separately checks the immutable journal header.

This teaching prototype uses a shared secret. TCP traffic is visible and the acknowledgement is unauthenticated. Local physical entry and a time limit reduce exposure to network traffic but cannot prevent disruption. The key and application share MCU flash. Hardware isolation, readout protection and a tamper-resistant monotonic counter are outside scope. A production deployment needs a separate review.

An interrupted network transfer is resent from the start. An interrupted installation can restart copying or restore the backup. Rollback covers unconfirmed trials only. Confirming a build does not certify its business logic.

The [Keil boot project](Bootloader%20Project.uvprojx) and [Keil app project](Project/RVMDK（uv5）/BH-F103.uvprojx) are alternative build entry points. File references are checked. ARM GCC is the validated toolchain. Do not use a single project download in place of factory provisioning. Credentials previously embedded in the historical repository should be rotated. Removing them from this branch leaves historical commits intact.

See the [wire protocol and error table](Doc/OTA_README.md), [SHA-256 attribution](Update/sha256/README.md) and [ESP-AT reference](https://docs.espressif.com/projects/esp-at/en/release-v2.1.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html).
