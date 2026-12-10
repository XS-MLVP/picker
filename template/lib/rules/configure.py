"""Turn export settings into Ninja variables, selected includes and file dependencies.

Compiler and simulator commands live in the included .ninja files. No compiler,
SDK inspection or simulator is needed to produce this first, queryable graph.
"""
import os
from pathlib import Path
import sys
from common import arguments, load, paths, write


def configure(cfg, package=None):
    top, sim, lang = cfg['top'], cfg['sim'], cfg['lang']
    # Bootstrap older --sdir trees with the installed reader, without running their scripts.
    names = {} if Path('rules/configure.py').is_file() else {
        'configure.py': 'configure_project.py', 'find_inputs.py': 'discover_build_inputs.py',
        'inputs.json': 'build_inputs.json', 'inputs.ninja': 'discovered_sources_and_sdk_files.ninja',
        'toolchain.ninja': 'toolchain_and_make_overrides.ninja', 'offsets.ninja': 'native_signal_addresses.ninja',
    }
    def rule(name):
        return 'rules/' + names.get(name, name)

    package_file = Path(lang) / names.get('inputs.json', 'inputs.json')
    if package is None:
        package = load(package_file)
    if not (Path(lang) / 'build.ninja').is_file():
        sys.exit(f'Missing build rules for the exported language package: {lang}/build.ninja')
    mac = cfg['lib_suffix'] == 'dylib'
    vendor = sim in ('vcs', 'uvs')
    native = cfg['mem_direct']
    sdk = Path(cfg['sdk_root']) / package['sdk']
    lines = [
        f'# Generated from rules/project.json and {package_file}.',
        'ninja_required_version = 1.10',
        f'top = {top}', f'sim = {sim}', f'{sim} = {sim}',
        'package_dir = ' + ('UT_' + top if cfg['verbose'] else '.'),
        'release_target = ' + ('test' if cfg['example'] else 'package'),
        'discovery_input = ' + ('model-files' if native else 'build/model.json'),
        'dut_library = libUT' + top + '.' + cfg['lib_suffix'],
        'model_archive = build/libDPI' + top + '.a',
        'simulator_define = -DUSE_' + sim.upper(),
        'sdk_lib = ' + arguments([cfg['lib']]), 'sdk_include = ' + arguments([cfg['include']]),
        'binding_sdk = ' + arguments([sdk]),
    ]
    if package.get('jni_headers'):
        lines.extend(['jni_suffix = ' + ('jnilib' if mac else cfg['lib_suffix']),
                      'sdk_jar = ' + str(sdk).replace('$', '$$')])
    if native:
        lines.extend(['picker = ' + arguments([cfg['picker']]),
                      'address_templates = ' + arguments([Path(cfg['templates']) / 'mem_direct'])])
    if sim == 'vcs':
        lines.append('verdi_flags = ' + ('-debug_access+all' if cfg['verdi_mode'] == 'modern' else
                     '-P "$$VERDI_HOME/share/PLI/VCS/LINUX64/novas.tab" -P pli.tab'))
    if sim == 'verilator' and mac:
        lines.append('mac_sim_ldflags = -Wl,-U,__Z15vl_time_stamp64v,-U,__Z13sc_time_stampv')
    # Load common commands first. The selected simulator adds its link flags;
    # the language package sets the delivery layout before we declare any copies.
    lines.extend(['', 'include rules/dut.ninja',
                  'include rules/platform/' + ('darwin' if mac else 'elf') + '.ninja',
                  f'include rules/simulators/{sim}.ninja', '',
                  'binding_runtime_flags = $sdk_link -Wl,-rpath,$origin $sdk_rpath -Wl,-rpath,$origin/xspcomm $vendor_binding_flags -ldl',
                  f'include {lang}/build.ninja', ''])

    # Only a few edges depend on the package layout and the simulator's outputs.
    libraries = ['$native_dir/$dut_library']
    lines.append('build $native_dir/$dut_library: copy build/$dut_library')
    if vendor:
        libraries.append(f'$native_dir/libDPI{top}.so')
        lines.append(f'build $native_dir/libDPI{top}.so: copy build/libDPI{top}.so')
    lines.append('build binding-libs: phony ' + ' '.join(libraries))
    if 'dpi_header_dir' in package:
        header = package['dpi_header_dir'] + '/UT_' + top + '_dpi.hpp'
        # A phony target with no inputs is always dirty. The DUT header is
        # also needed on GSIM, which does not emit a separate DPI header.
        deps = ['dut_base.hpp']
        if sim != 'gsim':
            lines.append(f'build {header}: copy $dpi_header')
            deps.append(header)
        elif package.get('model_headers'):
            deps.append('runtime-files')
        lines.append('build binding-dpi-headers: phony ' + ' '.join(deps))
    if 'copy_sdk_file' in package:
        copied = '$package_dir/' + package['copy_sdk_file']
        if cfg['copy_sdk']:
            lines.append(f'build {copied}: copy $sdk_jar')
        lines.append('build binding-sdk: phony $sdk_jar' + (' ' + copied if cfg['copy_sdk'] else ''))
    if native:
        lines.append('include ' + rule('offsets.ninja'))
    else:
        lines.append('build $signal_database: copy rules/ports.seed')
    lines.append('build compile: phony build/$dut_library $signal_database')
    inputs = ['config.ninja', 'rules/project.json', f'{lang}/build.ninja', package_file,
              rule('configure.py'), rule('find_inputs.py'), 'rules/common.py', rule('toolchain.ninja')]
    if native:
        inputs.append('rules/native.py')
    lines.extend(['', '# Reload the project when settings or discovered inputs change.',
                  'build build.ninja | build/configured: configure $discovery_input | ' + paths(inputs[:4]) + ' $',
                  '    ' + paths(inputs[4:]) + ' || ' + rule('inputs.ninja'), ''])
    return write('build.ninja', '\n'.join(lines))


if __name__ == '__main__':
    cfg = load('rules/project.json')
    if sys.argv[1:] == ['jobs']:
        available = len(os.sched_getaffinity(0)) if hasattr(os, 'sched_getaffinity') else os.cpu_count()
        print(cfg['jobs'] or available or 1)
    elif sys.argv[1:] == ['export']:
        configure(cfg)
    else:
        sys.exit('usage: configure.py {export|jobs}')
