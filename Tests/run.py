"""One-command local and CI checks. No hardware, external network or real keys."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import socket
import struct
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/"Tools"))
import ota


def image(n, seed):
    # Synthetic fixture for boundaries and cuts. Never flash this.
    data = bytearray((i*17+seed) & 255 for i in range(n))
    struct.pack_into("<II", data, 0, 0x20005000, ota.APP+237)
    data[64:80] = b"\0,CLOSED+IPD,\r\n!"
    assert len(data) == n
    return bytes(data)


def rejected(function, *args):
    try:
        function(*args)
    except (OSError, ValueError):
        return
    raise AssertionError("Invalid input accepted")


def transport(packet):
    # A real loopback TCP stream verifies the client, not the ESP hardware.
    with socket.socket() as listener, ThreadPoolExecutor(max_workers=1) as pool:
        listener.bind(("127.0.0.1", 0))
        listener.listen()
        listener.settimeout(4)
        for ack in (b"STAGED\n", b""):
            future = pool.submit(ota.push, "127.0.0.1", packet, listener.getsockname()[1])
            with listener.accept()[0] as device:
                device.settimeout(4)
                with device.makefile("rb") as stream:
                    assert stream.read(len(packet)) == packet
                device.sendall(ack)
            if ack:
                future.result()
            else:
                rejected(future.result)


def project_checks():
    projects = list(ROOT.rglob("*.uvprojx"))
    assert len(projects) == 2
    for project in projects:
        doc = ET.parse(project)
        for entry in doc.iter("FilePath"):
            assert (project.parent/entry.text.replace("\\", "/")).is_file(), entry.text
        files = {x.text for x in doc.iter("FileName")}
        assert {"ota.c", "sha256.c", "bsp_spi_flash.c"} <= files
        assert "esp8266.c" not in files and "onenet.c" not in files
        if "main.c" in files:
            assert {"stream.c", "ota_tcp.c", "esp8266_ota.c"} <= files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sanitize", action="store_true", help="GCC with ASan/UBSan on Linux")
    args = parser.parse_args()
    if not __debug__:
        raise SystemExit("Run without -O so that assertions are enabled")
    os.chdir(ROOT)
    project_checks()
    subprocess.run([sys.executable, "Tools/build.py"], check=True)
    boot = Path("build-out/boot.bin").read_bytes()
    app = Path("build-out/app.bin").read_bytes()
    key = bytes(range(32))  # Synthetic fixtures only. Never provision a device with this.
    first, second = image(1025, 2), image(1025, 7)
    packet = ota.pack(second, 2, key)
    assert ota.inspect_packet(packet, key) == 2
    rejected(ota.inspect_packet, packet+b"x", key)
    rejected(ota.inspect_packet, packet, os.urandom(32))
    for data in [boot, first[:255], image(ota.LIMIT+1, 9),
                 bytes(4)+first[4:], first[:4]+struct.pack("<I", ota.APP+236)+first[8:]]:
        rejected(ota.pack, data, 2, key)
    for k in (bytes(32), bytes([255])*32, os.urandom(31)):
        rejected(ota.pack, first, 2, k)
    for v in (0, -1, 2**32):
        rejected(ota.pack, first, v, key)
    transport(packet)
    print("PASS tool validation, TCP loopback and missing acknowledgement", flush=True)
    cases = [ota.factory(boot, first, 1, key), packet, ota.pack(image(ota.LIMIT, 11), 3, key),
             ota.factory(boot, app, 1, key), ota.pack(app, 2, key), ota.pack(image(1025, 23), 3, key)]
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        paths = [folder/str(i) for i in range(len(cases))]
        for path, data in zip(paths, cases):
            ota.write_new(path, data)
        rejected(ota.write_new, paths[0], b"must not overwrite")
        exe = folder/("model.exe" if os.name == "nt" else "model")
        extra = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                 "-fno-omit-frame-pointer", "-no-pie"] if args.sanitize else []
        subprocess.run(["gcc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                        *extra, "-IBSP", "-IUpdate", "-IOnenet", "Tests/model.c",
                        "Update/ota.c", "Update/stream.c", "Update/sha256/sha256.c",
                        "Onenet/ota_tcp.c", "-o", exe], check=True)
        subprocess.run([exe, *paths], check=True)


if __name__ == "__main__":
    main()
