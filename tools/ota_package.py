#!/usr/bin/env python3
"""Wrap a Telink .bin in a Zigbee OTA header, optionally for a bridge channel."""
import argparse
import binascii
from pathlib import Path
import struct

OTA_MAGIC = b'\x5d\x02'


def package(bin_path, out_path, manufacturer_id, image_type, file_version, header_string):
    firmware = bytearray(bin_path.read_bytes())
    if firmware[6:8] != OTA_MAGIC:
        padding = 16 - len(firmware) % 16
        if padding < 16:
            firmware += b'\xff' * padding
        firmware[0x18:0x1c] = (len(firmware) + 4).to_bytes(4, 'little')
        firmware[6:8] = OTA_MAGIC
        crc = binascii.crc32(firmware) ^ 0xffffffff
        firmware += crc.to_bytes(4, 'little')

    hs = header_string.encode()
    if len(hs) > 31:
        raise SystemExit('header string is longer than 31 bytes')
    header_size = 56
    total_size = len(firmware) + header_size + 6
    header = struct.Struct('<I5HIH32sI').pack(
        0xbeef11e, 0x100, header_size, 0, manufacturer_id, image_type,
        file_version, 2, hs + b'\0' * (32 - len(hs)), total_size,
    )
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(header + struct.pack('<HI', 0, len(firmware)) + firmware)
    print(out_path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('bin', type=Path)
    parser.add_argument('-o', '--output', type=Path)
    parser.add_argument('-m', '--manufacturer-id', type=lambda x: int(x, 0), default=0x1141)
    parser.add_argument('-i', '--image-type', type=lambda x: int(x, 0), required=True)
    parser.add_argument('-v', '--file-version', type=lambda x: int(x, 0), required=True)
    parser.add_argument('-s', '--header-string', default='Fortify')
    args = parser.parse_args()
    out = args.output or args.bin.with_name(
        f'{args.manufacturer_id:04x}-{args.image_type:04x}-{args.file_version:08x}-{args.bin.stem}.zigbee'
    )
    package(args.bin, out, args.manufacturer_id, args.image_type, args.file_version, args.header_string)


if __name__ == '__main__':
    main()
