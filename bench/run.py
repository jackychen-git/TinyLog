"""Run from any directory. No dependencies outside the standard library."""
import argparse
import csv
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build' / 'bench'
COMMON = ['-std=c99', '-Wall', '-Wextra', '-Werror', '-pedantic', '-Iinclude',
          '-DTINYLOG_ENABLE_STDOUT=0']
CASES = {
    'baseline': ['-DBENCH_BASELINE'],
    'filtered': ['-DTINYLOG_MIN_LEVEL=TINYLOG_FILTER_INFO'],
    'sync': [],
    'async': ['-DTINYLOG_ENABLE_ASYNC=1'],
}
WORK = 'bench/workload.c'
LIB = 'src/tinylog.c'


def run(*command):
    return subprocess.check_output(command, cwd=ROOT, text=True).strip()


def report(name, columns, rows):
    with (OUT / name).open('w', newline='', encoding='utf-8') as stream:
        writer = csv.writer(stream)
        writer.writerow(columns)
        writer.writerows(rows)
    print(' '.join(columns))
    for row in rows:
        print(' '.join(map(str, row)))


def timings(cc):
    rows = []
    platform = [] if os.name == 'nt' else ['-DBENCH_POSIX', '-D_POSIX_C_SOURCE=200809L']
    for mode, flags in CASES.items():
        exe = OUT / (mode + ('.exe' if os.name == 'nt' else ''))
        # Not linking the library makes any surviving filtered call a link error.
        sources = [WORK, 'bench/timing.c']
        if mode in ('sync', 'async'):
            sources.append(LIB)
        run(cc, *COMMON, '-O2', *platform, *flags, *sources, '-o', exe)
        for sink in (['memory', 'uart'] if LIB in sources else ['none']):
            result = run(exe, sink).split(',')
            if len(result) != 5:
                raise RuntimeError(f'Unexpected benchmark output: {result}')
            rows.append([mode, sink, *result])
    report('timing.csv', ['mode', 'sink', 'samples', 'bytes', 'call_mean_ns',
                          'call_max_ns', 'pump_mean_ns'], rows)


def sections(size, obj):
    flash = ram = 0
    for line in run(size, '-A', obj).splitlines():
        fields = line.split()
        if len(fields) < 2 or not fields[0].startswith('.'):
            continue
        section, length = fields[0], int(fields[1])
        if section.startswith(('.text', '.rodata', '.ARM.exidx', '.ARM.extab', '.data')):
            flash += length
        if section.startswith(('.data', '.bss')):
            ram += length
    if not flash:
        raise RuntimeError(f'No code sections in {obj}')
    return flash, ram


def footprint(cc, size, kernel):
    # Only for freestanding object compilation. Never link a substitute libc.
    headers = OUT / 'arm-headers'
    headers.mkdir(exist_ok=True)
    (headers / 'stdio.h').write_text(
        '#include <stddef.h>\n#include <stdarg.h>\n'
        'int snprintf(char *, size_t, const char *, ...);\n'
        'int vsnprintf(char *, size_t, const char *, va_list);\n', encoding='ascii')
    arm = ['--no-default-config', '--target=arm-none-eabi', '-mcpu=cortex-m4',
           '-mthumb', '-mfloat-abi=soft', '-ffreestanding', '-Os', '-fstack-usage',
           '-I', headers]
    cases = dict(CASES)
    if kernel:
        cases['freertos'] = ['-DTINYLOG_ENABLE_FREERTOS=1', '-Ibench/arm',
                             '-isystem', kernel / 'include',
                             '-isystem', kernel / 'portable' / 'GCC' / 'ARM_CM4F']
    rows = []
    for mode, flags in cases.items():
        flash = ram = 0
        frames = {}
        for source in ([WORK] if mode in ('baseline', 'filtered') else [WORK, LIB]):
            obj = OUT / f'{mode}-{Path(source).stem}.o'
            run(cc, *arm, *COMMON, *flags, '-c', source, '-o', obj)
            rom_bytes, ram_bytes = sections(size, obj)
            flash += rom_bytes
            ram += ram_bytes
            for line in obj.with_suffix('.su').read_text(encoding='utf-8').splitlines():
                location, count, kind = line.split('\t')
                if kind != 'static':
                    raise RuntimeError('Non-static stack usage: ' + line)
                frames[location.rsplit(':', 1)[-1]] = int(count)
        largest = max(frames, key=lambda name: frames[name])
        rows.append([mode, flash, ram, frames[largest], largest])
    report('cortex-m4.csv', ['mode', 'rom_sections_B', 'static_ram_B',
                             'largest_frame_B', 'function'], rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc', default='clang', help='host C compiler')
    parser.add_argument('--arm', action='store_true', help='also analyze Cortex-M4 objects')
    parser.add_argument('--clang', default='clang', help='ARM-capable Clang')
    parser.add_argument('--size', default='llvm-size')
    parser.add_argument('--freertos', type=Path, help='FreeRTOS-Kernel root (implies --arm)')
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    print(run(args.cc, '--version').splitlines()[0])
    timings(args.cc)
    if args.arm or args.freertos:
        print(run(args.clang, '--version').splitlines()[0])
        footprint(args.clang, args.size, args.freertos.resolve() if args.freertos else None)
    print('Results:', OUT)


if __name__ == '__main__':
    main()
