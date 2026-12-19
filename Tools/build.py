"""Build two independently linked, unprovisioned ARM images. No flashing."""
import argparse
import os
from pathlib import Path
import struct
import subprocess

ROOT = Path(__file__).resolve().parents[1]
COMMON = ["Build/startup.c", "Libraries/CMSIS/system_stm32f10x.c",
          "Libraries/FWlib/src/stm32f10x_flash.c", "Update/ota.c",
          "Update/sha256/sha256.c", "BSP/bsp_spi_flash.c"]
APP = ["Main/main.c", "Main/stm32f10x_it.c", "BSP/bsp_usart.c",
       "APP/bsp_oled.c", "Update/stream.c", "Onenet/esp8266_ota.c",
       "Onenet/ota_tcp.c", "Libraries/FWlib/src/misc.c",
       *[f"Libraries/FWlib/src/stm32f10x_{m}.c" for m in ("gpio", "rcc", "usart")]]
INCLUDES = ["Main", "Libraries/CMSIS", "Libraries/FWlib/inc", "Update", "BSP", "APP", "Onenet"]


def build(target):
    app = target == "app"
    base, limit = (0x08002000, 44*1024) if app else (0x08000000, 8192)
    sources = COMMON + (APP if app else ["Bootloader/bootloader.c"])
    stem = Path("build-out") / target
    subprocess.run(["arm-none-eabi-gcc", "-mcpu=cortex-m3", "-mthumb", "-Os",
                    "-std=gnu11", "-ffunction-sections", "-fdata-sections",
                    "-Wall", "-DSTM32F10X_MD", "-DUSE_STDPERIPH_DRIVER",
                    f"-DVECT_TAB_OFFSET={base-0x08000000}",
                    *["-I"+d for d in INCLUDES], *sources,
                    "-nostartfiles", "--specs=nano.specs", "--specs=nosys.specs",
                    f"-Wl,--defsym=IMAGE_BASE={base},--defsym=IMAGE_SIZE={limit}",
                    f"-Wl,--gc-sections,-Map={stem}.map", "-TBuild/f103.ld",
                    "-o", str(stem)+".elf"], check=True)
    subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", str(stem)+".elf",
                    str(stem)+".bin"], check=True)
    data = stem.with_suffix(".bin").read_bytes()
    sp, reset = struct.unpack_from("<II", data)
    if not (256 <= len(data) <= limit and sp == 0x20005000 and reset & 1
            and base+236 <= reset < base+len(data)):
        raise ValueError(f"{target} has invalid size or vectors")
    print(f"{target}: {len(data)}/{limit} bytes, MSP={sp:#010x}, Reset={reset:#010x}")
    subprocess.run(["arm-none-eabi-size", str(stem)+".elf"], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", choices=("boot", "app", "all"), default="all", nargs="?")
    args = parser.parse_args()
    os.chdir(ROOT)
    Path("build-out").mkdir(exist_ok=True)
    for image in (("boot", "app") if args.image == "all" else [args.image]):
        build(image)
