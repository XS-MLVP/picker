"""Read export settings, then locate the UVM toolchain only when building."""
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import sysconfig
import tempfile


def token(p):
    return str(p).replace('$', '$$').replace(' ', '$ ').replace(':', '$:')


def write(name, text):
    target = Path(name)
    if target.is_file() and target.read_text() == text:
        return
    with tempfile.NamedTemporaryFile('w', dir=target.parent, delete=False) as tmp:
        tmp.write(text)
    os.replace(tmp.name, target)


with open('uvm_project.json') as stream:
    project = json.load(stream)
pkg = Path(project['package'])
if not re.fullmatch(r'[A-Za-z_][A-Za-z_0-9]*', str(pkg)) or pkg.is_symlink():
    sys.exit('Invalid generated UVM package directory')
build = pkg / 'build'
# Keep each transaction a separate path; spaces inside a filename are literal.
rtl = token(project['rtl']) + ' ' if project['rtl'] else ''
transactions = ' '.join(token(p) for p in project['transactions'])
vlogan = ('build $builddir/vlogan.stamp: vlogan $uvm/src/uvm_pkg.sv $uvmc/src/connect/sv/uvmc_pkg.sv '
          + rtl + '$example_sv | $pkg/xagent.sv $pkg/utils_pkg.sv ' + transactions + ' || $builddir/syscan.stamp')
lines = ['# From uvm_project.json; tool paths and SDK files are added at build time.',
         'pkg = ' + str(pkg), 'builddir = $pkg/build',
         'example_sv = ' + ('example-uvm.sv' if Path('example-uvm.sv').is_file() else 'example.sv')]
if sys.argv[1:] == ['project']:
    write('uvm-paths.ninja', '\n'.join([*lines, vlogan, 'build sdk-files: phony uvm_project.json', '']))
    sys.exit(0)
if sys.argv[1:] == ['clean']:
    for path in (build, pkg / 'work'):
        if path.is_dir():
            shutil.rmtree(path)
    (pkg / '_tlm_pbsb.so').unlink(missing_ok=True)
    sys.exit(0)

required = ('VCS_HOME', 'VERDI_HOME', 'UVM_HOME', 'UVMC_HOME')
missing = [k for k in required if not os.getenv(k)]
if missing:
    sys.exit('Set ' + ', '.join(missing) + ' to build the UVM example')
vcs, verdi, uvm, uvmc = (Path(os.environ[k]).resolve() for k in required)
include = os.getenv('XSP_COMM_INCLUDE')
if not include:
    details = subprocess.check_output(['picker', '--show_xcom_lib_location_cpp'], text=True)
    include = next(s.split(':', 1)[1].strip() for s in details.splitlines() if s.startswith('Include:'))
sdk = Path(os.getenv('XSP_PYTHON') or subprocess.check_output(['picker', '--show_xcom_lib_location_python'], text=True).splitlines()[-1]) / 'xspcomm'
if not sdk.is_dir():
    sys.exit('Python SDK directory not found: ' + str(sdk))
tlm = os.getenv('XSP_COMM_TLM') or Path(include).parent / 'share/xspcomm/tlm'
pli = verdi / 'share/PLI/VCS/LINUX64'
values = dict(vcs=vcs, uvm=uvm, uvmc=uvmc, pli=pli, tlm=tlm)
shell = dict(vcs_arg=vcs, uvm_arg=uvm, uvmc_arg=uvmc, pli_arg=pli, sdk_include=include,
             python_include=sysconfig.get_path('include'), interpreter=sys.executable)
values.update((k, shlex.quote(str(v))) for k, v in shell.items())
lines.extend(k + ' = ' + str(v).replace('$', '$$') for k, v in values.items())
lines.append(vlogan)
delivered, directories = [], []
for directory, dirs, files in os.walk(sdk):
    dirs[:] = sorted(d for d in dirs if d != '__pycache__')
    directories.append(directory.replace('\\', '\\\\').replace(' ', '\\ ').replace('#', '\\#').replace('$', '$$'))
    for name in sorted(files):
        src = Path(directory, name)
        dst = pkg / 'xspcomm' / src.relative_to(sdk)
        lines.append(f'build {token(dst)}: copy {token(src)}')
        delivered.append(token(dst))
lines.append('build sdk-files: phony ' + ' '.join(delivered))
write('uvm-paths.ninja', '\n'.join(lines) + '\n')
build.mkdir(exist_ok=True)
(build / 'sdk.d').write_text('build.ninja: ' + ' '.join(directories) + '\n')
