#!/usr/bin/env python3
"""Generate a zigpy_local OTA index from .zigbee files."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct


def entry(path, index_dir, manufacturer_name, model, copy):
    if copy:
        target = index_dir / path.name
        if target.resolve() != path.resolve():
            shutil.copyfile(path, target)
        path = target
    data = path.read_bytes()
    _, _, _, _, manufacturer_id, image_type, file_version, _, _, _ = struct.unpack(
        '<I5HIH32sI', data[:56]
    )
    return {
        'path': os.path.relpath(path.resolve(), index_dir.resolve()),
        'file_version': file_version,
        'file_size': len(data),
        'image_type': image_type,
        'manufacturer_id': manufacturer_id,
        'manufacturer_names': [manufacturer_name],
        'model_names': [model],
        'checksum': 'sha3-256:' + hashlib.sha3_256(data).hexdigest(),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('images', nargs='+', type=Path)
    parser.add_argument('-o', '--output', type=Path, required=True)
    parser.add_argument('-m', '--manufacturer-name', default='Fortify')
    parser.add_argument('--model', required=True)
    parser.add_argument('--copy', action='store_true', help='copy images next to the index')
    args = parser.parse_args()
    index_dir = args.output.parent
    firmwares = [entry(p, index_dir, args.manufacturer_name, args.model, args.copy) for p in args.images]
    args.output.write_text(json.dumps({'firmwares': firmwares}, indent=2) + '\n')


if __name__ == '__main__':
    main()
