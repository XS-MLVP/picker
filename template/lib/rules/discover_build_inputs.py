"""Record Make overrides and enumerate inputs that Ninja cannot know at export."""
import os
from pathlib import Path
import re
import shlex
import shutil
import sys
import subprocess
from common import arguments, depfile, flags, load, paths, write
from configure_project import configure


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
    """Record Make overrides once, so later direct Ninja runs use the same toolchain."""
    env = os.environ
    def enabled(name):
        return env.get(name, str(cfg[name.lower()])).upper() in ('ON', 'TRUE', '1')

    sim = cfg['sim']
    tool = shutil.which((env.get('GSIM_EXECUTABLE') or sim) if sim == 'gsim' else sim)
    if not tool:
        sys.exit(sim + ' not found on PATH')
    cflags = env.get('CFLAGS', cfg['cflags'])
    cpp, libs, inputs = compiler_args(cflags)
    prefix = flags(env.get('LDFLAGS', ''))
    if not inputs and not any(a.startswith(('-l', '-framework', '-weak_framework')) or
            (a.startswith('-Wl,') and re.search(r',(-l[^,]+|[^,]+\.(?:a|so|o|dylib))(?:,|$)', a)) for a in libs):
        prefix, libs = libs + prefix, []
    tool = os.path.abspath(tool)
    values = dict(export_cxxflags=cpp + flags(env.get('CXXFLAGS', '')), link_prefix=prefix, export_ldlibs=libs,
                  export_simflags=flags(env.get('SIMULATOR_FLAGS', cfg['vflags'])))
    values[sim] = [tool]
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
    if sim == 'verilator':
        feature_flags, defines = [], []
        trace = env.get('TRACE', cfg['trace'])
        if trace in ('fst', 'vcd'):
            feature_flags.append('--trace-fst' if trace == 'fst' else '--trace')
            defines.append('-DVL_TRACE')
        for option, switches, define in [('VPI', ['--vpi', '--public-flat-rw'], 'VL_VPI'),
                                         ('CHECKPOINTS', ['--savable'], 'VL_SAVEABLE'),
                                         ('COVERAGE', ['--coverage'], 'VL_COVERAGE')]:
            if enabled(option):
                feature_flags.extend(switches)
                defines.append('-D' + define)
        values['feature_flags'] = feature_flags
        values['feature_defines'] = defines
        if enabled('COVERAGE'):
            lines.append('coverage_target = verilator-coverage')
        if env.get('VERILATOR_ROOT'):
            sim_env.append('VERILATOR_ROOT=' + env['VERILATOR_ROOT'])
    elif sim in ('vcs', 'uvs'):
        homes = ('VCS_HOME', 'VERDI_HOME') if sim == 'vcs' else ('UVS_HOME', 'UVD_HOME')
        for name in homes:
            if not env.get(name):
                sys.exit(name + ' is required')
            sim_env.append(name + '=' + env[name])
        if enabled('VPI'):
            values['feature_flags'] = ['+vpi', '-debug_access+all'] if sim == 'vcs' else ['-debug', 'cbk']
        lines.append('coverage_enabled = ' + ('1' if enabled('COVERAGE') else '0'))
        if sim == 'vcs' and enabled('COVERAGE'):
            values['feature_defines'] = ['-DVCS_COVERAGE']
        if cflags:
            values['vendor_cflags'] = ['-CFLAGS' if sim == 'vcs' else '-cflags', cflags]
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
            platform = 'darwin' if cfg['lib_suffix'] == 'dylib' else 'linux'
            values['jni_includes'] = ['-I' + str(jni), '-I' + str(jni / platform)]
    if cfg['mem_direct']:
        values['probe_ldlibs'] = flags(env.get('LDLIBS', ''))
        values['probe_settings'] = [env.get('MEM_DIRECT_PCH', 'auto'), int(env.get('PICKER_JOBS') or 0)]
    if cfg['lib_suffix'] == 'dylib':
        values['prefer_brew'] = ['no' if env.get('CXX') else 'yes']
    values['sim_env'] = sim_env
    lines.extend(k + ' = ' + arguments(v) for k, v in values.items() if v)
    lines.append('build user-link-inputs: phony rules/project.json ' + paths(inputs))
    return write('rules/toolchain_and_make_overrides.ninja', '\n'.join(lines) + '\n')


def discover(cfg, package, pkg, stage, coverage, coverage_dir, args):
    """After translation, describe concrete model objects, address probes and SDK copies."""
    top = cfg['top']
    sim = cfg['sim']
    model = load('build/model.json')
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
        if 'copy_sdk_to' in package:
            tree(Path(cfg['sdk_root']) / package['sdk'], pkg / package['copy_sdk_to'])
        if 'copy_libraries' in package:
            lib = Path(cfg['lib'])
            directories.append(lib)
            for so in sorted(lib.glob(package['copy_libraries'])):
                copy(so, pkg / so.name)
    if sim in ('vcs', 'uvs'):
        vendor = 'libDPI' + top + ('.so.daidir' if sim == 'vcs' else '.so.db')
        tree(Path('build') / vendor, stage / vendor)
    if sim == 'vcs' and coverage == '1':
        delivered.append('coverage/coverage')
        tree(Path('build') / (top + '.vdb'), Path(coverage_dir) / (top + '.vdb'))
    if sim == 'gsim' and package.get('model_headers'):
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
    if sim == 'vcs':
        libdir = model['vcs_lib']
        values['vcs_lib'] = [libdir]
        lines.append('build vcs-link-inputs: phony ' + paths(Path(libdir) / p for p in ('vcs_tls.o', 'vcs_save_restore.o')))
    if sim in ('verilator', 'gsim'):
        model_flags = model.get('cflags', [])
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
    if cfg['mem_direct']:
        mode, jobs, *args = args
    allow_brew = cfg['lib_suffix'] == 'dylib' and args.pop(0) == 'yes'
    if allow_brew and args == ['c++'] and shutil.which('brew'):
        brew = subprocess.run(['brew', '--prefix', 'llvm'], capture_output=True, text=True)
        llvm = Path(brew.stdout.strip())
        if brew.returncode == 0 and (llvm / 'bin/clang++').is_file():
            args = [str(llvm / 'bin/clang++')]
            values['cxx'] = args
            values['model_includes'].insert(0, '-I' + str(llvm / 'include/c++/v1'))
            values['platform_ldflags'] = ['-L' + str(llvm / p) for p in ('lib/c++', 'lib')]
    if cfg['mem_direct']:
        from native import probe_objects
        sources = [Path(p) for p in load('build/addresses.json') if p.endswith('.cpp')]
        header = Path(model['root_header']) if sim == 'verilator' else None
        edges, objects = probe_objects(sources, header, args, mode, int(jobs), Path('mem_direct'), ' || build/addresses.json')
        lines.extend(edges)
        libs = f'build/libUT{top}.' + cfg['lib_suffix'] + ' link-inputs'
        if sim == 'verilator':
            libs += f' build/libDPI{top}.a'
        lines.append('build mem_direct/export.bin: link_probes ' + objects + ' | ' + libs)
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
    package_file = Path(config['lang']) / 'build_inputs.json'
    package_inputs = load(package_file)
    if sys.argv[1:] == ['settings']:  # Make records its environment before launching Ninja.
        settings(config, package_inputs)
        configure(config, package_inputs)
    else:  # Ninja regenerates its entry manifest and then reloads it.
        _, step, pkg, stage, coverage, coverage_dir, *args = sys.argv
        changed = configure(config, package_inputs)
        settings_file = Path('rules/toolchain_and_make_overrides.ninja')
        if step == 'settings' or any(p.stat().st_mtime_ns > settings_file.stat().st_mtime_ns
                                     for p in (Path('rules/project.json'), package_file)):
            changed = settings(config, package_inputs) or changed
        # Arguments came from the old graph. Reload before discovering files in a new layout.
        stamp = Path('build/configured')
        if step == 'settings' or changed:
            stamp.unlink(missing_ok=True)
        else:
            discover(config, package_inputs, Path(pkg), Path(stage), coverage, coverage_dir, args)
            stamp.touch()
        Path('build.ninja').touch()
