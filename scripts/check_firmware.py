#!/usr/bin/env python3
"""Check and optionally package the X4 application offline. Never access a device."""
import argparse
import hashlib
import operator
import re
import struct
import sys
import tempfile
from functools import reduce
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APP = 0x10000
SLOT = 0x640000
TAG = b"CROSSPOINT-BOARD-V1:x4;"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def check_image(name, data):
    require(len(data) >= 64 and data[0] == 0xE9 and 0 < data[1] <= 16, f"{name}: invalid image")
    require(data[2] == 2 and data[3] >> 4 == 4, f"{name}: expected 16 MiB DIO")
    require(data[12:14] == b"\x05\0", f"{name}: expected ESP32-C3")
    require(data[23] == 1, f"{name}: missing appended digest")
    cursor, check = 24, 0xEF
    drom = []
    for _ in range(data[1]):
        address, size = struct.unpack_from("<II", data, cursor)
        cursor += 8
        require(cursor + size < len(data), f"{name}: truncated segment")
        chunk = data[cursor:cursor + size]
        check = reduce(operator.xor, chunk, check)
        if 0x3C000000 <= address < 0x3C800000:
            drom.append(chunk)
        cursor += size
    tail = cursor | 15
    require(tail + 33 == len(data) and data[tail] == check, f"{name}: invalid segment checksum")
    require(hashlib.sha256(data[:-32]).digest() == data[-32:], f"{name}: invalid image digest")
    return drom


def check_partitions(table):
    expected = [
        (1, 2, 0x9000, 0x5000, b"nvs"),
        (1, 0, 0xE000, 0x2000, b"otadata"),
        (0, 0x10, APP, SLOT, b"app0"),
        (0, 0x11, APP + SLOT, SLOT, b"app1"),
        (1, 0x82, 0xC90000, 0x360000, b"spiffs"),
        (1, 3, 0xFF0000, 0x10000, b"coredump"),
    ]
    require(len(table) == 0xC00, "unexpected partition table size")
    for i, entry in enumerate(expected):
        magic, kind, sub, offset, size, label, flags = struct.unpack_from("<HBBII16sI", table, 32 * i)
        require(magic == 0x50AA and flags == 0 and (kind, sub, offset, size, label.rstrip(b"\0")) == entry,
                f"partition {i} differs from the X4 layout")
    end = 32 * len(expected)
    require(table[end:end+2] == b"\xeb\xeb" and
            hashlib.md5(table[:end], usedforsecurity=False).digest() == table[end+16:end+32],
            "unexpected partitions or broken table checksum")


def check(directory):
    app = (directory / "firmware.bin").read_bytes()
    boot = (directory / "bootloader.bin").read_bytes()
    table = (directory / "partitions.bin").read_bytes()
    factory = (directory / "firmware.factory.bin").read_bytes()
    check_image("bootloader", boot)
    drom = check_image("firmware", app)
    require(app.count(b"CROSSPOINT-BOARD-V1:") == 1 and any(TAG in block for block in drom),
            "missing, ambiguous or incorrect CrossPoint X4 board tag")
    check_partitions(table)
    require(len(app) <= SLOT and len(boot) <= 0x8000, "X4 slot overflow")
    require(factory[:len(boot)] == boot and factory[0x8000:0x8000+len(table)] == table
            and factory[APP:] == app, "factory image differs from components")
    elf = (directory / "firmware.elf").read_bytes()
    require(elf[:6] == b"\x7fELF\x01\x01" and elf[18:20] == b"\xf3\0", "expected 32-bit RISC-V ELF")
    require(hashlib.sha256(elf).digest() == app[0xB0:0xD0], "firmware.bin differs from linked ELF")
    for name in ("assets/font.bin", "assets/pinyin.bin", "web/index.html"):
        data = (ROOT / name).read_bytes()
        require(data and any(data in segment for segment in drom), f"missing or stale flash resource {name}")
    # The linker map also lists discarded input sections. Only match symbols with code addresses.
    symbols = set(re.findall(r"^\s+0x(?:40|42)[a-f0-9]{6}\s+([^(\s]+)",
                             (directory / "firmware.map").read_text(errors="replace"), re.M))
    for name in ("writer::selectRecovery", "writer::armFirstBoot", "writer::keepWriter",
                 "esp_ota_set_boot_partition", "esp_ota_get_boot_partition",
                 "writer::Device::begin", "freeink::BleKeyboardHost::begin", "NimBLEDevice::init",
                 "ble_hs_start", "esp_wifi_init", "writer::SyncServer::start", "esp_deep_sleep_start"):
        require(name in symbols, f"missing linked code {name}")
    print(f"X4 verified offline · ESP32-C3 DIO 16 MiB · app {len(app):,}/{SLOT:,} bytes · "
          f"{SLOT - len(app):,} free")
    print(f"firmware.bin SHA-256 {hashlib.sha256(app).hexdigest()}")
    return app


def package(app):
    # A separate application-only file. Never publish a factory image, use
    # the OEM update filename, or discover and write a removable volume.
    target = ROOT / "build/sd/PocketWriter-X4.bin"
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent) as work:
        staged = Path(work) / target.name
        staged.write_bytes(app)
        require(staged.read_bytes() == app, "SD package differs from the verified image")
        staged.replace(target)
    print(f"CrossPoint SD application · {target.relative_to(ROOT)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, nargs="?", default=ROOT / ".pio/build/x4")
    parser.add_argument("--package", action="store_true", help="publish the checked app under build/sd")
    args = parser.parse_args()
    try:
        image = check(args.directory)
        if args.package:
            package(image)
    except (OSError, ValueError, struct.error) as error:
        sys.exit(f"X4 image check failed: {error}")
