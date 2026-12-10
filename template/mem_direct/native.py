"""Discover the compiler flags and dependencies shared by address-probe shards."""
import os
import subprocess
from common import arguments, paths, write


def address_flags(header, sources, compiler, mode, jobs, directory):
    clang = 'clang' in subprocess.check_output([*compiler, '--version'], text=True).lower()
    with header.open() as lines:
        timing = any('verilated_timing.h' in line for line in lines)
    flags = ['-fcoroutines'] if timing and not clang else []
    standard = '-std=c++20' if timing else '-std=c++17'
    prefix = directory / 'gen_addr_pch.hpp'
    pch = prefix.with_suffix('.hpp.pch' if clang else '.hpp.gch')
    jobs = min(jobs or os.cpu_count() or 1, os.cpu_count() or 1)
    waves = len(sources) > 3 * jobs if clang else len(sources) >= 3 and len(sources) > jobs
    heavy = not clang and len(sources) >= 3 and len(sources) * header.stat().st_size >= 6 * 1024**3
    use = mode == '1' or (mode == 'auto' and (pch.is_file() or waves or heavy))
    include = ['-include-pch', str(pch)] if clang else ['-include', str(prefix), '-fpch-deps']
    return standard, flags, (prefix, pch, include) if use else None


def probe_objects(sources, header, compiler, mode, jobs, directory, order_only=''):
    standard, extra, pch = '-std=c++17', [], None
    if header:
        standard, extra, pch = address_flags(header, sources, compiler, mode, jobs, directory)
    lines, objects, dependency = [], [], ''
    if pch:
        prefix, output, options = pch
        write(prefix, '#include "gen_addr.hpp"\n')
        lines += [f'build {output}: cxx {prefix} | {directory / "gen_addr.hpp"}', '  standard = ' + standard,
                  '  extra = ' + arguments(extra + ['-x', 'c++-header'])]
        extra += options
        dependency = ' | ' + str(output)
    for source in sources:
        obj = source.with_suffix('.o')
        lines += [f'build {paths([obj])}: cxx {paths([source])}{dependency}{order_only}',
                  '  standard = ' + standard, '  extra = ' + arguments(extra)]
        objects.append(obj)
    return lines, paths(objects)
