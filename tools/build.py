#!/usr/bin/env python3
"""Apply the Fortify patches to the pinned ZigbeeTLc tree and build one board."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
UPSTREAM = ROOT / 'vendor/ZigbeeTLc'
PATCHES = ROOT / 'firmware/patches'
EXTRA = ROOT / 'firmware/extra/src'
BOARDS = {
    'zg303z': {
        'define': 'BOARD_ZG303Z',
        'project': 'ZG303Z',
        'image_type': 0xF32C,
        'flash_bytes': 524288,
        'stack_end': 0x850000,
        'ldflags': '',
        'hw_test': False,
    },
    'zs304z': {
        'define': 'BOARD_ZS304Z',
        'project': 'ZS304Z',
        'image_type': 0xF304,
        'flash_bytes': 524288,
        'stack_end': 0x848000,
        'ldflags': '--defsym STACK_END=0x848000',
        'hw_test': True,
    },
}


def git(*args, cwd=ROOT):
    return subprocess.check_output(['git', '-C', str(cwd), *args], text=True).strip()


def run(*args, cwd=None):
    subprocess.run(args, cwd=cwd, check=True)


def version_info(args):
    count = int(git('rev-list', '--count', 'HEAD'))
    sha = git('rev-parse', '--short=7', 'HEAD')
    dirty = bool(git('status', '--porcelain'))
    date = git('show', '-s', '--format=%cd', '--date=format:%Y%m%d', 'HEAD')
    file_version = args.file_version if args.file_version is not None else 0x02000000 | (count & 0xFFFFFF)
    return {
        'count': count,
        'sha': sha,
        'dirty': dirty,
        'date': date,
        'file_version': file_version,
        'sw_build_id': sha + ('-dirty' if dirty else ''),
    }


def prepare_source(board, work, source):
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    src = work / 'ZigbeeTLc'
    origin = source.resolve() if source else UPSTREAM
    run('git', 'clone', '--no-hardlinks', str(origin), str(src))
    run('git', 'checkout', git('rev-parse', 'HEAD', cwd=origin), cwd=src)
    for path in EXTRA.rglob('*'):
        if path.is_file():
            target = src / 'src' / path.relative_to(EXTRA)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, target)
    series = [line.strip() for line in (PATCHES / 'series').read_text().splitlines() if line.strip()]
    for name in series:
        patch = PATCHES / name
        run('git', 'apply', '--check', str(patch), cwd=src)
        run('git', 'apply', str(patch), cwd=src)


def make_script(board, work, info, args, container):
    cfg = BOARDS[board]
    src = work / 'ZigbeeTLc'
    version_h = work / 'version.h'
    version_h.write_text(
        f'#define APP_BUILD {args.app_build:#x}\n'
        f'#define FILE_VERSION {info["file_version"]:#x}\n'
        f'#define BUILD_SW_ID "{info["sw_build_id"]}"\n'
        f'#define BUILD_DATE_CODE "{info["date"]}"\n'
    )
    root = Path('/work') if container else ROOT
    version_path = root / version_h.relative_to(ROOT)
    src_path = root / src.relative_to(ROOT)
    defines = f'-DBOARD={cfg["define"]} -include {version_path}'
    if args.compile_check:
        defines += ' -DZS304Z_COMPILE_CHECK=1'
    if args.hw_test:
        defines += ' -DZS304Z_HW_TEST=1'
    project = cfg['project']
    bin_path = './arteco-bin'
    targets = 'build/%s.elf build/%s.lst sizedummy' % (project, project) if args.compile_check else 'all'
    ldflags = cfg['ldflags']
    return f'''set -eu
cd {src_path}
tar -xjf tools/linux/tc32_gcc_v2.0.tar.bz2 -C tools/linux
python3 -m zipfile -e tools/SDK_z.zip SDK_z
make PYTHON=python3 PROJECT_NAME={project} BIN_PATH={bin_path} POJECT_DEF="{defines}" pre-build
make -j2 PYTHON=python3 PROJECT_NAME={project} BIN_PATH={bin_path} POJECT_DEF="{defines}" EXTRA_LDFLAGS="{ldflags}" ZNAME=Fortify-{project} {targets}
tools/linux/tc32/bin/tc32-elf-nm --defined-only build/{project}.elf > build/symbols.txt
tools/linux/tc32/bin/tc32-elf-objcopy -O binary -j .vectors build/{project}.elf build/vectors.dat
'''


def collect(board, work, info, args):
    cfg = BOARDS[board]
    src = work / 'ZigbeeTLc'
    symbols = {}
    for line in (src / 'build/symbols.txt').read_text().splitlines():
        fields = line.split()
        if len(fields) == 3:
            symbols[fields[2]] = int(fields[0], 16)
    vectors = (src / 'build/vectors.dat').read_bytes()
    word = lambda offset: int.from_bytes(vectors[offset:offset + 4], 'little')
    assert int.from_bytes(vectors[20:22], 'little') == cfg['image_type'], 'unexpected OTA image type'
    assert word(symbols['DAT0'] + 12) == cfg['stack_end'], 'startup stack end mismatch'
    assert word(symbols['FLL_D'] + 8) == cfg['stack_end'], 'startup stack end mismatch'
    assert symbols['_stack_end_'] == cfg['stack_end'], 'linker stack end mismatch'
    assert symbols['_ram_end_'] < symbols['_stack_end_']
    assert symbols['_bin_size_'] < cfg['flash_bytes']
    metadata = {
        'board': board,
        'upstream_revision': git('rev-parse', 'HEAD', cwd=src),
        'file_version': hex(info['file_version']),
        'image_type': hex(cfg['image_type']),
        'sw_build_id': info['sw_build_id'],
        'dirty': info['dirty'],
        'compile_check': args.compile_check,
        'hw_test': args.hw_test,
        'image_bytes': symbols['_bin_size_'],
        'stack_end': hex(symbols['_stack_end_']),
        'ram_end': hex(symbols['_ram_end_']),
        'patches': {
            name: hashlib.sha256((PATCHES / name).read_bytes()).hexdigest()
            for name in (PATCHES / 'series').read_text().split()
        },
    }
    artifacts = src / ('build' if args.compile_check else 'arteco-bin')
    if not args.compile_check:
        metadata['sha256'] = {
            p.name: hashlib.sha256(p.read_bytes()).hexdigest()
            for p in artifacts.iterdir()
            if p.is_file() and p.suffix in ('.bin', '.zigbee', '.elf', '.lst')
        }
    (work / 'build-info.json').write_text(json.dumps(metadata, indent=2) + '\n')
    print(json.dumps(metadata, indent=2))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--board', choices=BOARDS, required=True)
    parser.add_argument('--compile-check', action='store_true', help='compile and link only; no flashable images')
    parser.add_argument('--hw-test', action='store_true', help='ZS-304Z bench test image (no Zigbee)')
    parser.add_argument('--source', type=Path, help='local upstream clone to copy instead of the submodule')
    parser.add_argument('--native', action='store_true', help='build on Linux amd64 without Docker')
    parser.add_argument('--file-version', type=lambda x: int(x, 0), help='override the automatic OTA file version')
    parser.add_argument('--app-build', type=lambda x: int(x, 0), default=0x52, help='Basic appVersion build byte')
    args = parser.parse_args()
    if args.hw_test and not BOARDS[args.board]['hw_test']:
        parser.error(f'{args.board} has no hw-test image')

    head = git('rev-parse', 'HEAD', cwd=UPSTREAM)
    if not head:
        parser.error('vendor/ZigbeeTLc is empty; run git submodule update --init')
    info = version_info(args)
    if info['dirty']:
        print(f'warning: working tree dirty; SW build id {info["sw_build_id"]}')
    work = ROOT / 'build' / args.board
    prepare_source(args.board, work, args.source)
    script = make_script(args.board, work, info, args, container=not args.native)
    if args.native:
        run('sh', '-c', script)
    else:
        run('docker', 'build', '--platform', 'linux/amd64', '-t', 'fortify-arteco-build',
            '-f', str(ROOT / 'tools/Dockerfile'), str(ROOT / 'tools'))
        run('docker', 'run', '--rm', '--platform', 'linux/amd64',
            '-v', f'{ROOT}:/work', 'fortify-arteco-build', 'sh', '-c', script)
    collect(args.board, work, info, args)


if __name__ == '__main__':
    main()
