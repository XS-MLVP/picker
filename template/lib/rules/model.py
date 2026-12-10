"""Read {{__SIMULATOR__}}'s generated files and record Ninja dependencies."""
import json
from pathlib import Path
import sys
from common import depfile, load, write

top = {{json(__TOP_MODULE_NAME__)}}
## if __SIMULATOR__ == "verilator"
import os
import re
import shlex
from common import flags


def version():
    text = Path('build/verilator.version').read_text().split()[1]
    return tuple(map(int, text.split('.')[:2]))


def select_format():
    if any(c.isspace() for c in str(Path.cwd())):
        sys.exit('Verilator project and build paths must not contain whitespace')
    required = (5, {% if __HAS_AGGREGATE_VIEWS__ %}48{% else %}20{% endif %})
    release = version()
    if release < required:
        sys.exit('Exported ports require Verilator %d.%03d or newer (found %d.%03d)' % (*required, *release))
    write('build/verilator.format', 'json' if release >= (5, 36) else 'cmake')


def scan():
    prefix = 'V' + top
    directory = Path('build', 'DPI' + top)
    release = version()
    if release >= (5, 36):
        data = load(directory / (prefix + '.json'))
        sources, opts, root = data['sources'], data['options'], data['system']['verilator_root']
    else:
        # Older Verilator emits the same source groups as set(...) records.
        text = (directory / (prefix + '.cmake')).read_text()
        root = re.search(r'^set\(VERILATOR_ROOT "([^"]+)"', text, re.MULTILINE).group(1)
        sources = {key.lower(): shlex.split(values.replace('${VERILATOR_ROOT}', root))
                   for key, values in re.findall(r'^set\(' + re.escape(prefix) + r'_(\w+) (.*?)\)$', text, re.MULTILINE)}
        opts = {'cflags': sources['user_cflags'], 'ldflags': sources['user_ldlibs'], 'use_timing': int(sources['timing'][0])}
        opts.update((key, int(sources[key][0])) for key in ('coverage', 'threads', 'trace_fst', 'trace_vcd'))
    defines = ['VM_%s=%d' % (k.upper(), int(opts.get(k, 0))) for k in ('coverage', 'threads', 'trace_fst', 'trace_vcd', 'trace_saif')]
    tracing = any(opts.get(k) for k in ('trace_fst', 'trace_vcd', 'trace_saif'))
    defines += ['VM_TIMING=%d' % opts['use_timing'], 'VM_TRACE=%d' % tracing]

    def paths(key):
        return [os.path.relpath(s) if s.startswith(str(Path.cwd()) + os.sep) else s for s in sources.get(key, [])]

    emitted = (directory / (prefix + '__ver.d')).read_text().split(' :', 1)[0]
    generated = [os.path.relpath(p) for p in shlex.split(emitted) if Path(p).suffix in ('.cpp', '.h', '.hpp')]
    if Path('build/model.json').exists():
        for old in set(load('build/model.json')['generated']) - set(generated):
            if Path(old).parent == directory:
                Path(old).unlink(missing_ok=True)
    libs = [arg for group in opts.get('ldflags', []) for arg in flags(group)] + ['-pthread']
    if sys.platform.startswith('linux'):
        libs.append('-latomic')
    if opts.get('trace_fst') and release >= (5, 50) and '-llz4' not in libs:
        libs.append('-llz4')
    root_header = str(directory / (prefix + '___024root.h'))
    # Missing byproducts rerun translation. The two declared Ninja outputs must
    # not also be implicit inputs of their own build edge.
    deps = paths('deps') + sorted(set(generated) - {root_header, str(directory / (prefix + '__Dpi.h'))})
    model = {'fast': paths('classes_fast') + paths('support_fast') + paths('user_classes'),
             'slow': paths('classes_slow') + paths('support_slow'), 'global': paths('global'),
             'includes': [root + '/include', root + '/include/vltstd', str(directory)], 'defines': defines,
             'cflags': [arg for group in opts.get('cflags', []) for arg in flags(group)], 'ldflags': libs,
             'root_header': root_header, 'generated': generated}
    return model, deps
## else if __SIMULATOR__ == "gsim"


def scan():
    directory = Path('build/_SRC')
    header = str(directory / (top + '.h'))
    generated = sorted(str(p) for p in directory.iterdir() if p.is_file())
    model = dict(fast=sorted(map(str, directory.glob('*.cpp'))), includes=[str(directory)],
                 root_header=header, generated=generated)
    return model, [top + '.fir', *(p for p in generated if p != header)]
## else
import os


def scan():
    home = Path(os.environ['{% if __SIMULATOR__ == "vcs" %}VCS_HOME{% else %}UVS_HOME{% endif %}'])
    deps = {Path('pli.tab')}
    dirs = set()
    entries = [line.strip().strip('"') for line in Path('filelist.f').read_text().splitlines()]
    for arg in entries + sys.argv[1:]:
        if arg.startswith('+incdir+'):
            dirs.update(Path(d) for d in arg[8:].split('+') if d)
        elif arg.startswith('-I') and len(arg) > 2:
            dirs.add(Path(arg[2:]))
        elif Path(arg).is_file():
            deps.add(Path(arg))
            dirs.add(Path(arg).parent)
    for directory in dirs:
        deps.update(directory.glob('*.vh'))
        deps.update(directory.glob('*.svh'))
    sidecar = Path('build/libDPI' + top + '.so.{% if __SIMULATOR__ == "vcs" %}daidir{% else %}db{% endif %}')
    deps.update(p for p in sidecar.rglob('*') if p.is_file())
    includes = [str(home / 'include'), 'build'{% if __SIMULATOR__ == "vcs" %}, str(home / 'linux64/lib'){% endif %}]
    return dict(includes=includes{% if __SIMULATOR__ == "vcs" %}, vcs_lib=str(home / 'linux64/lib'){% endif %}), deps
## endif

## if __RW_TYPE__ == "MEM_DIRECT"

def publish_addresses(work):
    cfg = load('rules/project.json')
    header = Path(load('build/model.json')['root_header']).resolve()
    templates = Path(cfg['templates']) / 'mem_direct'
    dest = Path('mem_direct')
    dest.mkdir(exist_ok=True)
    generated = []
    for file in sorted((work / 'mem_direct').iterdir()):
        if file.is_file() and (file.suffix in ('.cpp', '.hpp') or file.name == 'Makefile'):
            write(dest / file.name, file.read_text())
            generated.append(str(dest / file.name))
    (work / (top + '.xscfg')).replace('build/address-input.seed')
    manifest = Path('build/addresses.json')
    if manifest.exists():
        for old in set(load(manifest)) - set(generated):
            stale = Path(old)
            if stale.parent == dest and stale.suffix == '.cpp':
                stale.unlink(missing_ok=True)
                stale.with_suffix('.o').unlink(missing_ok=True)
    dynamic = set(generated) - {'mem_direct/gen_addr.cpp', 'mem_direct/gen_addr.hpp'}
    depfile('build/addresses.d', manifest, [cfg['picker'], header, *templates.glob('*'), *header.parent.glob('*__Trace*.cpp'), *dynamic])
    write(manifest, json.dumps(generated))
## endif

if __name__ == '__main__':
## if __RW_TYPE__ == "MEM_DIRECT"
    if sys.argv[1:2] == ['addresses']:
        publish_addresses(Path(sys.argv[2]))
        sys.exit(0)
## endif
## if __SIMULATOR__ == "verilator"
    if sys.argv[1:] == ['format']:
        select_format()
        sys.exit(0)
## endif
    model, deps = scan()
    depfile('build/model.d', 'build/model.json', deps)
    write('build/model.json', json.dumps(model, sort_keys=True))
