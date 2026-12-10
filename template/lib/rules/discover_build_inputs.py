"""Record Make overrides and enumerate inputs that Ninja cannot know at export."""
import os
from pathlib import Path
import re
import shlex
import shutil
import sys
## if __SHARED_LIB_SUFFIX__ == "dylib"
import subprocess
## endif
from common import arguments, depfile, flags, load, paths, write


def compiler_args(text):
    """Separate -C compile options without reordering stateful linker switches."""
    compile_args, link_args, libraries = [], [], []
    tokens = iter(flags(text))
    for arg in tokens:
        if arg in ('-I', '-D', '-U', '-include', '-isystem', '-isysroot', '-iquote', '-idirafter',
                   '-imacros', '-Xclang', '-Xpreprocessor', '-Xassembler', '-x', '-B', '--sysroot'):
            compile_args.extend([arg, next(tokens)])
        elif arg in ('-L', '-l', '-Xlinker', '-lto_library', '-framework', '-weak_framework'):
            operand = next(tokens)
            link_args.extend([arg, operand])
            if arg in ('-Xlinker', '-lto_library') and re.search(r'\.(a|o|dylib|so(\.\d+)*)$', operand):
                libraries.append(operand)
        elif arg.startswith(('-l', '-L', '-Wl,')):
            link_args.append(arg)
        elif re.search(r'\.(a|o|dylib|so(\.\d+)*)$', arg):
            link_args.append(arg)
            libraries.append(arg)
        else:
            compile_args.append(arg)
            if arg.startswith(('-fsanitize', '-flto', '-fuse-ld', '-pthread', '--sysroot=')):
                link_args.append(arg)
    return compile_args, link_args, libraries


def settings(cfg, package):
    env = os.environ
    def enabled(name):
        return env.get(name, str(cfg[name.lower()])).upper() in ('ON', 'TRUE', '1')

    tool = shutil.which({% if __SIMULATOR__ == "gsim" %}env.get('GSIM_EXECUTABLE') or {% endif %}'{{__SIMULATOR__}}')
    if not tool:
        sys.exit('{{__SIMULATOR__}} not found on PATH')
    cflags = env.get('CFLAGS', cfg['cflags'])
    cpp, libs, inputs = compiler_args(cflags)
    prefix = flags(env.get('LDFLAGS', ''))
    if not inputs and not any(a.startswith(('-l', '-framework', '-weak_framework')) or
            (a.startswith('-Wl,') and re.search(r',(-l[^,]+|[^,]+\.(?:a|so|o|dylib))(?:,|$)', a)) for a in libs):
        prefix, libs = libs + prefix, []
    tool = os.path.abspath(tool)
    values = dict(export_cxxflags=cpp + flags(env.get('CXXFLAGS', '')), link_prefix=prefix, export_ldlibs=libs,
                  export_simflags=flags(env.get('SIMULATOR_FLAGS', cfg['vflags'])))
    values['{{__SIMULATOR__}}'] = [tool]
    sim_env = []
    if env.get('CXX'):
        values['cxx'] = shlex.split(env['CXX'])
    lines = ['# Build-machine settings; edit config.ninja or pass overrides to Make.',
             'simulator_file = ' + tool.replace('$', '$$'),
             'simulator_dir = ' + arguments([Path(tool).parent])]
    if 'VERBOSE' in env:
        lines.append('package_dir = ' + ('UT_' + cfg['top'] if enabled('VERBOSE') else '.'))
    if 'EXAMPLE' in env:
        lines.append('release_target = ' + ('test' if enabled('EXAMPLE') else 'package'))
## if __SIMULATOR__ == "verilator"
    trace = env.get('TRACE', cfg['trace'])
    features = ['trace_' + trace] if trace in ('fst', 'vcd') else []
    features += [name for name in ('vpi', 'checkpoints', 'coverage') if enabled(name.upper())]
    lines.append('feature_flags = ' + ' '.join('$' + name for name in features))
    defines = {'trace_fst': 'VL_TRACE', 'trace_vcd': 'VL_TRACE', 'vpi': 'VL_VPI',
               'checkpoints': 'VL_SAVEABLE', 'coverage': 'VL_COVERAGE'}
    values['feature_defines'] = ['-D' + defines[name] for name in features]
    if enabled('COVERAGE'):
        lines.append('coverage_target = verilator-coverage')
    if env.get('VERILATOR_ROOT'):
        sim_env.append('VERILATOR_ROOT=' + env['VERILATOR_ROOT'])
## else if __SIMULATOR__ == "vcs" or __SIMULATOR__ == "uvs"
    homes = ({% if __SIMULATOR__ == "vcs" %}'VCS_HOME', 'VERDI_HOME'{% else %}'UVS_HOME', 'UVD_HOME'{% endif %})
    for name in homes:
        if not env.get(name):
            sys.exit(name + ' is required')
    sim_env.extend(name + '=' + env[name] for name in homes)
    if enabled('VPI'):
        lines.append('feature_flags = $vpi')
    if enabled('COVERAGE'):
        lines.append('coverage_enabled = 1')
## if __SIMULATOR__ == "vcs"
        values['feature_defines'] = ['-DVCS_COVERAGE']
## endif
    if cflags:
        values['vendor_cflags'] = ['{% if __SIMULATOR__ == "vcs" %}-CFLAGS{% else %}-cflags{% endif %}', cflags]
## endif
    if package.get('python_interpreter'):
        interpreter = sys.executable
        if env.get('VIRTUAL_ENV'):
            venv = Path(env['VIRTUAL_ENV']) / 'bin/python3'
            if venv.is_file():
                interpreter = str(venv)
        values['interpreter'] = [interpreter]
    if package.get('jni_headers'):
        home = env.get('JAVA_HOME')
        javac = shutil.which('javac')
        if home or javac:
            jni = (Path(home) if home else Path(javac).resolve().parents[1]) / 'include'
            values['jni_includes'] = ['-I' + str(jni), '-I' + str(jni / '{% if __SHARED_LIB_SUFFIX__ == "dylib" %}darwin{% else %}linux{% endif %}')]
## if __RW_TYPE__ == "MEM_DIRECT"
    values['probe_ldlibs'] = flags(env.get('LDLIBS', ''))
    values['probe_settings'] = [env.get('MEM_DIRECT_PCH', 'auto'), int(env.get('PICKER_JOBS') or 0)]
## endif
## if __SHARED_LIB_SUFFIX__ == "dylib"
    values['prefer_brew'] = ['no' if env.get('CXX') else 'yes']
## endif
    values['sim_env'] = sim_env
    lines.extend(k + ' = ' + arguments(v) for k, v in values.items() if v)
    lines.append('build user-link-inputs: phony rules/project.json ' + paths(inputs))
    write('rules/toolchain_and_make_overrides.ninja', '\n'.join(lines) + '\n')


def discover(cfg, package, pkg, stage, model, args):
    top = cfg['top']
    lines, delivered, directories = [], [], []

    def copy(src, dst):
        lines.append(f'build {paths([dst])}: copy {paths([src])}')
        delivered.append(dst)

    def tree(src, dst):
        for root, dirs, files in os.walk(src):
            dirs[:] = sorted(d for d in dirs if d != '__pycache__')
            directories.append(root)
            for name in sorted(files):
                path = Path(root, name)
                copy(path, dst / path.relative_to(src))

    if pkg != Path('.'):
        for name in package.get('public_headers', []):
            copy(name, pkg / name)
    if cfg['copy_sdk']:
        for source, destination in package.get('sdk_trees', {}).items():
            tree(Path(source), pkg / destination)
        for source, pattern in package.get('sdk_libraries', {}).items():
            lib = Path(source)
            directories.append(lib)
            for so in sorted(lib.glob(pattern)):
                copy(so, pkg / so.name)
## if __SIMULATOR__ == "vcs" or __SIMULATOR__ == "uvs"
    vendor = 'libDPI' + top + '.so.{% if __SIMULATOR__ == "vcs" %}daidir{% else %}db{% endif %}'
    tree(Path('build') / vendor, stage / vendor)
## if __SIMULATOR__ == "vcs"
    coverage, coverage_dir, *args = args
    if coverage == '1':
        delivered.append('coverage/coverage')
        tree(Path('build') / (top + '.vdb'), Path(coverage_dir) / (top + '.vdb'))
## endif
## endif
    if package.get('model_headers'):
        for path in map(Path, model['generated']):
            if path.suffix in ('.h', '.hpp'):
                copy(path, pkg / path.name)
    lines.append('build runtime-files: phony rules/project.json ' + paths(delivered))
    sim_libs = model.get('ldflags', [])
    files = [p for p in sim_libs if not p.startswith('-') and Path(p).is_file()]
    lines.append('build link-inputs: phony user-link-inputs ' + paths(files))
    values = dict(model_includes=['-I' + p for p in model['includes']],
                  model_defines=['-D' + d for d in model.get('defines', [])],
                  sim_libs=sim_libs)
## if __SIMULATOR__ == "vcs"
    libdir = model['vcs_lib']
    values['vcs_lib'] = [libdir]
    lines.append('build vcs-link-inputs: phony ' + paths(Path(libdir) / p for p in ('vcs_tls.o', 'vcs_save_restore.o')))
## endif
## if __SIMULATOR__ == "verilator" or __SIMULATOR__ == "gsim"
    model_flags = model.get('cflags', [])
    if model_flags:
        values['model_cflags'] = model_flags
    objects = []
    for group in ('fast', 'slow', 'global'):
        for i, source in enumerate(model.get(group, [])):
            obj = f'build/obj/{group}/{i}-{Path(source).stem}.o'
            lines += [f'build {paths([obj])}: cxx {paths([source])} || build/model.json', f'  opt = $opt_{group}']
            if model_flags:
                lines.append('  extra = $model_cflags')
            objects.append(obj)
    lines.append(f'build build/libDPI{top}.a: archive ' + paths(objects))
## endif
## if __RW_TYPE__ == "MEM_DIRECT"
    mode, jobs, *args = args
## endif
## if __SHARED_LIB_SUFFIX__ == "dylib"
    if args.pop(0) == 'yes' and args == ['c++'] and shutil.which('brew'):
        brew = subprocess.run(['brew', '--prefix', 'llvm'], capture_output=True, text=True)
        llvm = Path(brew.stdout.strip())
        if brew.returncode == 0 and (llvm / 'bin/clang++').is_file():
            args = [str(llvm / 'bin/clang++')]
            values['cxx'] = args
            values['model_includes'].insert(0, '-I' + str(llvm / 'include/c++/v1'))
            values['platform_ldflags'] = ['-L' + str(llvm / p) for p in ('lib/c++', 'lib')]
## endif
## if __RW_TYPE__ == "MEM_DIRECT"
    from native import probe_objects
    sources = [Path(p) for p in load('build/addresses.json') if p.endswith('.cpp')]
    header = {% if __SIMULATOR__ == "verilator" %}Path(model['root_header']){% else %}None{% endif %}
    edges, objects = probe_objects(sources, header, args, mode, int(jobs), Path('mem_direct'), ' || build/addresses.json')
    lines.extend(edges)
    lines.append('build mem_direct/export.bin: link_probes ' + objects +
                 f' | build/libUT{top}.{{__SHARED_LIB_SUFFIX__}} link-inputs{% if __SIMULATOR__ == "verilator" %} build/libDPI{top}.a{% endif %}')
## endif
    variables = [k + ' = ' + arguments(v) for k, v in values.items() if v]
    write('rules/discovered_sources_and_sdk_files.ninja',
          '\n'.join(['# Generated by rules/discover_build_inputs.py from model, probe and SDK inputs.', *variables, '', *lines, '']))
    depfile('build/discover.d', 'build.ninja', directories)
    # Export leaves the initial database inspectable until its destination is known.
    db = Path(top + '.xscfg')
    if stage != Path('.') and db.is_file() and db.read_bytes() == Path('rules/ports.seed').read_bytes():
        db.unlink()


if __name__ == '__main__':
    config = load('rules/project.json')
    package_inputs = load(Path(config['lang']) / 'build_inputs.json')
    if sys.argv[1] == 'settings':
        settings(config, package_inputs)
    else:
        discover(config, package_inputs, Path(sys.argv[2]), Path(sys.argv[3]), load('build/model.json'), sys.argv[4:])
