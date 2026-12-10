"""Discover model flags and address shard filenames for the standalone build."""
import os
from pathlib import Path
import shlex
import subprocess
import sys
from common import arguments, depfile, flags, write
from native import probe_objects

top = {{json(__TOP_MODULE_NAME__)}}
sim = {{json(__SIMULATOR__)}}
sdk = {{json(__XSPCOMM_LIB__)}}
include = {{json(__XSPCOMM_INCLUDE__)}}
compiler = shlex.split(os.getenv('MEM_DIRECT_CMAKE_CXX') or os.getenv('CXX') or 'c++')
base = flags(os.getenv('MEM_DIRECT_BASE_CXXFLAGS') or os.getenv('CXXFLAGS', '')) + flags(os.getenv('CFLAGS', ''))
sources = sorted(Path('.').glob('*.cpp'))
includes = flags(os.getenv('MEM_DIRECT_INCLUDES', ''))
libs = flags(os.getenv('MEM_DIRECT_MODEL_LDLIBS', ''))
header = None
if sim == 'verilator':
    model = Path('../build', 'DPI' + top)
    archive = '../build/libDPI' + top + '.a'
    if not includes:
        root = subprocess.check_output(['verilator', '--getenv', 'VERILATOR_ROOT'], text=True).strip()
        includes = ['-I' + root + '/include', '-I' + root + '/include/vltstd', '-I' + str(model)]
    header = model / ('V' + top + '___024root.h')
    link = ['-Wl,-force_load,' + archive] if sys.platform == 'darwin' else ['-Wl,--whole-archive', archive, '-Wl,--no-whole-archive']
    if not libs:
        libs = ['-pthread'] + (['-latomic'] if sys.platform.startswith('linux') else [])
        if os.getenv('TRACE') == 'fst' and sys.platform.startswith('linux'):
            libs.append('-llz4')
else:
    mac = sys.platform == 'darwin'
    archive = '../build/libUT' + top + ('.dylib' if mac else '.so')
    includes = includes or ['-I../build/_SRC']
    link = ['-L../build', '-lUT' + top, '-Wl,-rpath,' + ('@loader_path' if mac else '$ORIGIN') + '/../build']

values = dict(cxx=compiler, base_flags=base, sdk_include=[include], sdk_lib=[sdk],
              model_flags=includes + flags(os.getenv('MEM_DIRECT_MODEL_DEFINES', '')), model_libs=link + libs,
              ldflags=flags(os.getenv('MEM_DIRECT_BASE_LDFLAGS') or os.getenv('LDFLAGS', '')), ldlibs=flags(os.getenv('LDLIBS', '')))
edges, objects = probe_objects(sources, header, compiler, os.getenv('MEM_DIRECT_PCH', 'auto'), int(os.getenv('NPROC') or 0), Path('.'))
lines = [k + ' = ' + arguments(v) for k, v in values.items()]
lines += ['', *edges, 'build export.bin: link ' + objects + ' | ' + archive, '']
write('sources.ninja', '\n'.join(lines))
depfile('.configure.d', 'build.ninja', [header] if header else [])
# Ninja reloads the source list when the primary manifest is acknowledged.
Path('.configured').touch()
Path('build.ninja').touch()
