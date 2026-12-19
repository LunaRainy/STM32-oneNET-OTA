"""Provision an STM32F103C8 or deliver one authenticated OTA1 package."""
import argparse
import hashlib
import hmac
import os
from pathlib import Path
import secrets
import socket
import struct
import time
import zlib

BASE = 0x08000000
APP = BASE + 8192
LIMIT = 44 * 1024
HEADER = struct.Struct("<4sIII")
SIZE = HEADER.size + 32
RECORD = 0xF800


def check_key(key):
    if len(key) != 32 or key in (bytes(32), b"\xff"*32):
        raise ValueError("Expected 32 nonblank binary key bytes")
    return key


def check_image(image, address=APP, limit=LIMIT):
    if not 256 <= len(image) <= limit:
        raise ValueError(f"Image must be 256..{limit} bytes")
    sp, reset = struct.unpack_from("<II", image)
    if sp & 7 or not 0x20000000 < sp <= 0x20005000:
        raise ValueError("Invalid initial MSP")
    if not reset & 1 or not address+236 <= reset < address+len(image):
        raise ValueError(f"Bad Reset_Handler for {address:#010x}. Check the linker origin")


def pack(image, version, key):
    check_image(image)
    if not 1 <= version <= 0xffffffff:
        raise ValueError("Build number must be a positive uint32")
    head = HEADER.pack(b"OTA1", APP, version, len(image))
    tag = hmac.digest(check_key(key), head + image, "sha256")
    return head + tag + image


def inspect_packet(packet, key=None):
    if len(packet) < SIZE:
        raise ValueError("Missing header")
    magic, address, version, length = HEADER.unpack_from(packet)
    if (magic, address) != (b"OTA1", APP) or not version or length != len(packet)-SIZE:
        raise ValueError("Invalid OTA1 header or length")
    check_image(packet[SIZE:])
    if key is not None and not hmac.compare_digest(packet, pack(packet[SIZE:], version, key)):
        raise ValueError("Authentication failed")
    return version


def factory(boot, image, version, key):
    check_image(boot, BASE, 8192)
    manifest = pack(image, version, key)[:SIZE]
    # Page A is factory-confirmed. Page B and every unused byte remain erased.
    initial = manifest + struct.pack("<IHHHH", zlib.crc32(manifest),
                                     0xa55a, 0xffff, 0x2468, 0xffff)
    flash = bytearray(b"\xff" * 65536)
    flash[:len(boot)] = boot
    flash[8192:8192+len(image)] = image
    flash[0xf000:0xf020] = key
    flash[RECORD:RECORD+len(initial)] = initial
    return bytes(flash)


def write_new(path, data):
    # Never clobber a previously provisioned device key or a release file.
    fd = os.open(path, os.O_CREAT | os.O_WRONLY | os.O_EXCL |
                 getattr(os, "O_BINARY", 0), 0o600)
    with os.fdopen(fd, "wb") as dest:
        dest.write(data)


def push(host, packet, port=5000):
    version = inspect_packet(packet)
    with socket.create_connection((host, port), timeout=8) as conn:
        conn.settimeout(12)
        # Pace below 115200 8N1. Packet boundaries need not match +IPD or pages.
        for offset in range(0, len(packet), 256):
            conn.sendall(packet[offset:offset+256])
            time.sleep(0.04)
        with conn.makefile("rb") as response:
            if response.readline(32) != b"STAGED\n":
                raise ValueError("Missing STAGED reply. Check the display before retrying")
    print(f"Device reported STAGED for build {version}. Check the trial on the board.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    gen = actions.add_parser("keygen", help="Create a per-device secret outside the repository")
    gen.add_argument("out", type=Path)
    for name in ("factory", "pack"):
        cmd = actions.add_parser(name)
        if name == "factory":
            cmd.add_argument("boot", type=Path)
        cmd.add_argument("app", type=Path)
        cmd.add_argument("--key", type=Path, required=True)
        cmd.add_argument("--version", type=int, required=True)
        cmd.add_argument("--out", type=Path, required=True)
    view = actions.add_parser("inspect")
    view.add_argument("file", type=Path)
    view.add_argument("--key", type=Path)
    deliver = actions.add_parser("push")
    deliver.add_argument("file", type=Path)
    deliver.add_argument("host")
    args = parser.parse_args()
    try:
        if args.action == "keygen":
            write_new(args.out, secrets.token_bytes(32))
            print("Keep the generated key private and backed up.")
        elif args.action == "factory":
            data = factory(args.boot.read_bytes(), args.app.read_bytes(),
                           args.version, args.key.read_bytes())
            write_new(args.out, data)
            print("PRIVATE 64 KiB SWD image at 0x08000000. Contains the device key. Do not share.")
        elif args.action == "pack":
            packet = pack(args.app.read_bytes(), args.version, args.key.read_bytes())
            write_new(args.out, packet)
            print(f"OTA1 build {args.version}, {len(packet)} bytes including header")
        elif args.action == "inspect":
            packet = args.file.read_bytes()
            version = inspect_packet(packet, args.key.read_bytes() if args.key else None)
            print(f"OTA1 build {version}, payload {len(packet)-SIZE} bytes")
            print("Packet SHA-256:", hashlib.sha256(packet).hexdigest())
            print("HMAC verified" if args.key else "Structure only. HMAC not checked.")
        else:
            push(args.host, args.file.read_bytes())
    except (ValueError, OSError) as exc:
        parser.exit(1, f"{args.action}: {exc}\n")


if __name__ == "__main__":
    main()
