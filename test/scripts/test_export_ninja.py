"""End-to-end regression for exported Ninja projects."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
PICKER = Path(os.environ.get('PICKER_BIN', ROOT / 'build/bin/picker')).resolve()


class NinjaExport(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix='picker-ninja-')
        self.addCleanup(temp.cleanup)
        self.base = Path(temp.name)
        self.project = self.base / 'Sum'

    def command(self, args, cwd=None, success=True, env=None):
        result = subprocess.run(args, cwd=cwd or self.project, text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=300, env=env)
        self.assertEqual(result.returncode == 0, success, result.stdout[-5000:])
        return result.stdout

    def simulate(self, expected):
        self.command([sys.executable, '-c', 'from Sum import DUTSum; d=DUTSum(); d.a.value=7; d.Step(1); '
                      f'assert d.b.value == {expected}, d.b.value; d.Finish()'], self.base)

    def test_incremental_export(self):
        header = self.base / 'delta.svh'
        header.write_text('`define DELTA 1\n')
        rtl = self.base / 'Sum.sv'
        rtl.write_text('`include "delta.svh"\nmodule Sum #(parameter W=4) '
                       '(input logic [W-1:0] a, output logic [`OUT_WIDTH-1:0] b);\n'
                       'assign b = a + `DELTA; endmodule\n')
        (self.base / 'files.f').write_text('+incdir+.\nSum.sv\n')
        self.command([PICKER, 'export', '--fs', self.base / 'files.f', '--sname', 'Sum', '--tdir', self.project,
                      '--sdir', ROOT / 'template', '--lang', 'python', '-j', '2',
                      '--rtl-param', 'W=8', '--rtl-define', 'OUT_WIDTH=8'], self.base)
        self.simulate(8)
        manifest = (self.project / 'build.ninja').read_text()
        self.assertIn('include dut.ninja', manifest)
        binding = (self.project / 'python/build.ninja').read_text()
        self.assertEqual(binding, (ROOT / 'template/python/build.ninja').read_text())
        self.assertIn('swig -c++ -python -interface _UT_Sum', self.command(['ninja', '-t', 'commands', '_UT_Sum.so']))
        self.assertIn('libUTSum.so', self.command(['ninja', '-t', 'query', 'binding-libs']))
        self.assertIn('-f VSum.mk', self.command(['ninja', '-t', 'commands', 'build/libDPISum.a']))
        self.assertFalse((self.project / 'Makefile').exists())
        self.assertFalse(list((self.project / 'rules').rglob('*.py')))
        self.assertFalse(list(self.project.rglob('*.json')))
        self.assertFalse((self.project / 'rules/offsets.ninja').exists())
        self.assertEqual([p.name for p in (self.project / 'rules/simulators').iterdir()], ['verilator.ninja'])
        self.assertFalse((self.project / 'rules/platform').exists())
        self.assertTrue(all(p.suffix == '.ninja' for p in (self.project / 'rules').rglob('*') if p.is_file()))
        self.assertFalse((self.project / 'pli.tab').exists())
        self.assertFalse((self.project / 'coverage').exists())
        self.assertIn('no work to do', self.command(['ninja', '-j2']))
        wrapper = self.project / 'build/binding/wrapper.o'
        compiled = wrapper.stat().st_mtime_ns
        header.write_text('`define DELTA 5\n')
        self.command(['ninja', '-j2'])
        self.simulate(12)
        self.assertEqual(compiled, wrapper.stat().st_mtime_ns)

        obj = next((self.project / 'build/DPISum').glob('*.o'))
        initial = obj.stat().st_mtime_ns
        config = self.project / 'config.ninja'
        config.write_text(config.read_text() + '\ncxxflags = -DNINJA_FLAG_TEST=1\n')
        self.command(['ninja', '-j2'])
        self.assertNotEqual(initial, obj.stat().st_mtime_ns)
        compiled = {p: p.stat().st_mtime_ns for p in (self.project / 'build').rglob('*.o')}
        config.write_text(config.read_text() + '\nldlibs = -lpicker_absent_for_test\n')
        self.command(['ninja', '-j2'], success=False)
        config.write_text(config.read_text() + '\nldlibs = -lm\n')
        self.command(['ninja', '-j2'])
        self.assertEqual(compiled, {p: p.stat().st_mtime_ns for p in compiled})
        (self.project / 'libUT_Sum.py').unlink()
        self.command(['ninja', '-j2'])
        self.simulate(12)
        self.assertFalse((self.project / 'xspcomm/xspcomm').exists())

        config.write_text(config.read_text() + '\npackage_dir = UT_$top\n')
        self.command(['ninja', '-j2'])
        self.assertIn('    UT_Sum/_UT_Sum.so\n', self.command(['ninja', '-t', 'query', 'package']))
        self.command([sys.executable, '-c', 'from UT_Sum import DUTSum; d=DUTSum(); d.Finish()'])
        config.write_text(config.read_text() + '\npackage_dir = .\n')
        self.command(['ninja', '-j2'])
        self.assertIn('    _UT_Sum.so\n', self.command(['ninja', '-t', 'query', 'package']))

        (self.project / 'python/example.py').write_text('raise SystemExit(42)\n')
        self.command(['ninja', '-j2', 'test'], success=False)
        self.command(['ninja', '-t', 'clean'])
        self.assertTrue(config.is_file())
        ports = self.project / 'build/ports.bin'
        expected = ports.read_bytes()
        ports.unlink()
        self.command(['ninja', '-j2'])
        self.assertEqual(expected, ports.read_bytes())
        self.simulate(12)
        self.assertEqual(manifest, (self.project / 'build.ninja').read_text())

    def test_vendor_commands_and_failure_recovery(self):
        # Capture the actual argv from the generated graph without a VCS/UVS license.
        tools = self.base / 'tools'
        tools.mkdir()
        env = {**os.environ, 'PATH': str(tools) + os.pathsep + os.environ['PATH']}
        for var in ('UVD_HOME', 'UVS_HOME', 'VERDI_HOME', 'VCS_HOME'):
            env[var] = str(self.base / var)
        for simulator in ('vcs', 'uvs'):
            with self.subTest(simulator=simulator):
                self.project = self.base / simulator
                self.command([PICKER, 'export', ROOT / 'example/Adder/Adder.v', '--sname', 'Adder',
                              '--sim', simulator, '--coverage', '--vpi', '--autobuild', 'false',
                              '--tdir', self.project, '--sdir', ROOT / 'template', '--cp_lib', 'false'], self.base)
                tool = tools / simulator
                tool.write_text('#!/bin/sh\nexit 7\n')
                tool.chmod(0o755)
                self.command(['ninja', 'build/libDPIAdder.so'], env=env, success=False)
                self.assertFalse((self.project / 'build/libDPIAdder.so').exists())
                tool.write_text('''#!/usr/bin/env python3
from pathlib import Path
import json, sys
Path('argv.json').write_text(json.dumps(sys.argv[1:]))
lib = Path(sys.argv[sys.argv.index('-o') + 1]); lib.touch()
Path('vc_hdrs.h').touch()
suffix = '.daidir' if Path(sys.argv[0]).name == 'vcs' else '.db'
sidecar = Path(str(lib) + suffix); sidecar.mkdir(exist_ok=True)
(sidecar / 'design').touch()
''')
                self.command(['ninja', 'build/libDPIAdder.so'], env=env)
                args = json.loads((self.project / 'build/argv.json').read_text())
                self.assertIn('Adder_top.sv', args)
                self.assertIn('filelist.f', args)
                self.assertIn('+vpi' if simulator == 'vcs' else 'cbk', args)
                self.assertIn('-cm_dir' if simulator == 'vcs' else '-covdir', args)
                sim_rules = Path('rules/simulators') / (simulator + '.ninja')
                self.assertEqual((self.project / sim_rules).read_bytes(), (ROOT / 'template/lib' / sim_rules).read_bytes())
                files = (self.project / 'build.ninja').read_text()
                self.assertIn('libDPIAdder.so' + ('.daidir' if simulator == 'vcs' else '.db') + '/design', files)
                if simulator == 'vcs':
                    self.assertIn('coverage/coverage', files)

    def test_incremental_address_shards(self):
        rtl = self.base / 'Many.sv'
        signals = ''.join(f'  logic keep_{i} /*verilator public_flat*/;\n' for i in range(5001))
        rtl.write_text(f'module Many(output logic q);\n{signals}assign q = keep_0;\nendmodule\n')
        self.command([PICKER, 'export', rtl, '--sname', 'Many', '--rw', 'mem_direct', '--lang', 'cpp',
                      '--sdir', ROOT / 'template', '--tdir', self.project, '--autobuild', 'false', '-j', '3'], self.base)
        self.command(['ninja', '-j3', 'compile'])
        probe = self.project / 'mem_direct'
        shards = sorted(probe.glob('offsets_*.cpp'))
        self.assertEqual([s.name for s in shards], ['offsets_0.cpp', 'offsets_1.cpp'])
        before = {p: p.stat().st_mtime_ns for p in probe.glob('*.o')}
        shards[1].touch()
        self.command(['ninja', '-j3', 'compile'])
        self.assertEqual({p for p in before if p.stat().st_mtime_ns != before[p]}, {shards[1].with_suffix('.o')})

        with (self.project / 'config.ninja').open('a') as config:
            config.write('\nprobe_ldlibs = -lm\n')
        link = self.command(['ninja', '-j3', 'compile'])
        self.assertIn('LINK mem_direct/export.bin', link)
        self.assertNotIn('CXX', link)
        self.assertNotIn('Configure', link)
        self.assertIn('no work to do', self.command(['ninja', 'compile']))

        shards[1].unlink()
        self.command(['ninja', '-j3', 'compile'])
        self.assertTrue(shards[1].is_file())
        self.assertEqual(before[shards[0].with_suffix('.o')], shards[0].with_suffix('.o').stat().st_mtime_ns)

        database = self.project / 'Many.xscfg'
        expected = database.read_bytes()
        database.unlink()
        shutil.rmtree(self.project / 'build')
        self.assertIn('Read Many ports', self.command(['ninja', '-j3', 'compile']))
        self.assertEqual(database.read_bytes(), expected)
        self.assertIn('no work to do', self.command(['ninja', 'compile']))

    def test_missing_ninja_templates(self):
        templates = self.base / 'templates'
        probe = templates / 'mem_direct'
        probe.mkdir(parents=True)
        rtl = ROOT / 'example/Adder/Adder.v'
        for directory, missing in ((templates, 'lib/dut.ninja'), (probe, 'probe.ninja')):
            with self.subTest(directory=directory):
                result = self.command([PICKER, 'export', rtl, '--sname', 'Adder', '--sdir', directory,
                                       '--tdir', self.project, '--autobuild', 'false'], self.base, success=False)
                self.assertIn(str(directory / missing), result)
                self.assertFalse(self.project.exists())

    def test_resume_autobuild_without_ninja(self):
        empty_path = {**os.environ, 'PATH': str(self.base / 'no-tools')}
        result = self.command([PICKER, 'export', ROOT / 'example/Adder/Adder.v', '--sname', 'Adder',
                               '--sdir', ROOT / 'template', '--tdir', self.project, '-j', '2'],
                              self.base, env=empty_path, success=False)
        self.assertIn('Cannot find ninja on PATH', result)
        self.assertIn(f'ninja -C {self.project} -j2', result)
        self.assertTrue((self.project / 'build.ninja').is_file())
        self.command(['ninja', '-j2', 'package'])
        self.assertIn('no work to do', self.command(['ninja', '-j2']))

    def test_gsim_generated_sources(self):
        fir = self.base / 'Sum.fir'
        fir.write_text('circuit Sum :\n  module Sum :\n    input a : UInt<8>\n    output b : UInt<8>\n    b <= a\n')
        templates = self.base / 'custom templates'
        for directory in ('lib', 'mem_direct', 'python'):
            shutil.copytree(ROOT / 'template' / directory, templates / directory)
        with (templates / 'mem_direct/gen_addr.hpp').open('a') as header:
            header.write('\n// Custom address template\n')
        with (templates / 'python/build.ninja').open('a') as binding:
            binding.write('\n## Ordinary Ninja comment with literal {{braces}} and {% text %}\n')
        self.command([PICKER, 'export', fir, '--sim', 'gsim', '--access-mode', 'mem_direct', '--source_module_name', 'Sum',
                      '--source_dir', templates, '--target_dir', self.project, '--language', 'python',
                      '--autobuild', 'false'], self.base)
        binding_rules = (self.project / 'python/build.ninja').read_text()
        self.assertEqual(binding_rules, (templates / 'python/build.ninja').read_text())
        self.assertIn('swig -c++', binding_rules)
        # Exercise the GSIM adapter and native offset packaging against a small
        # fixture in the same generated C++ format used by the layout tests.
        header = self.base / 'Sum.h'
        header.write_text('''#pragma once
#include <cstdint>
struct SSum {
    uint32_t _var_start;
    uint8_t a; // width = 8
    uint8_t b; // width = 8
    uint32_t _var_end;
    void set_a(uint8_t x) { a = x; }
    uint8_t get_b() { return b; }
    void step();
};
''')
        (self.base / 'Sum.cpp').write_text('#include "Sum.h"\nvoid SSum::step() { b = a + 1; }\n')
        tool = self.base / 'gsim'
        tool.write_text('''#!/bin/sh
set -eu
test "$1" = '--dir=_SRC'
test "${2##*/}" = 'Sum.fir'
cp "$(dirname "$0")"/Sum.h "$(dirname "$0")"/Sum.cpp _SRC/
''')
        tool.chmod(0o755)
        with (self.project / 'config.ninja').open('a') as config:
            config.write(f'\nsimulator = {tool}\n')
        ports = self.project / 'build/ports.bin'
        expected = ports.read_bytes()
        ports.unlink()
        self.assertIn('Read Sum ports', self.command(['ninja', '-j2']))
        self.assertEqual(expected, ports.read_bytes())
        self.assertIn('mem_direct/offsets_0.o', self.command(['ninja', '-t', 'query', 'mem_direct/export.bin']))
        self.assertIn('Custom address template', (self.project / 'mem_direct/gen_addr.hpp').read_text())
        self.simulate(8)

    def test_uvm_example_build(self):
        transaction = self.base / "RTL inputs $'with:spaces" / 'adder_trans.sv'
        transaction.parent.mkdir()
        shutil.copyfile(ROOT / 'example/Pack/adder_trans.sv', transaction)
        self.command([PICKER, 'pack', transaction.relative_to(self.base), '-e'], self.base)
        self.project = self.base / 'uvmpy'
        self.assertEqual((self.project / 'uvm.ninja').read_bytes(), (ROOT / 'template/uvm/uvm.ninja').read_bytes())
        self.assertFalse((self.project / 'Makefile').exists())
        self.assertIn(str(Path('..') / transaction.relative_to(self.base)),
                      self.command(['ninja', '-t', 'query', 'adder_trans/build/vlogan.stamp']))
        tools = self.base / 'tools'
        tools.mkdir()
        env = {**os.environ, 'PATH': os.pathsep.join([str(tools), str(PICKER.parent), os.environ['PATH']]),
               'XSP_COMM_TLM': str(ROOT / 'dependence/xcomm/integrations/tlm')}
        for name in ('VCS_HOME', 'VERDI_HOME', 'UVM_HOME', 'UVMC_HOME'):
            env[name] = str(self.base / name)
        for name in ('UVM_HOME/src/uvm_pkg.sv', 'UVMC_HOME/src/connect/sc/uvmc.cpp', 'UVMC_HOME/src/connect/sv/uvmc_pkg.sv',
                     'UVM_HOME/src/dpi/uvm_dpi.cc', 'VCS_HOME/linux64/lib/vcs_tls.o',
                     'VERDI_HOME/share/PLI/VCS/LINUX64/novas.tab', 'VERDI_HOME/share/PLI/VCS/LINUX64/pli.a'):
            path = self.base / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        # Record the licensed tools' invocations. SWIG, Ninja and the SDK copy run normally.
        for name in ('syscan', 'vlogan', 'vcs'):
            tool = tools / name
            tool.write_text('''#!/usr/bin/env python3
from pathlib import Path
import json, subprocess, sys
name = Path(sys.argv[0]).name
with open('calls', 'a') as log:
    print(json.dumps([name, *sys.argv[1:]]), file=log)
if name == 'vcs':
    subprocess.run(['cc', '-shared', '-x', 'c', '/dev/null', '-o', sys.argv[sys.argv.index('-o') + 1]], check=True)
''')
            tool.chmod(0o755)
        self.command(['ninja', '-j2', 'comp', 'copy_xspcomm'], env=env)
        calls = self.project / 'calls'
        first = calls.read_text()
        self.assertEqual([json.loads(line)[0] for line in first.splitlines()], ['syscan', 'vlogan', 'vcs'])
        self.assertTrue((self.project / 'adder_trans/tlm_pbsb.py').is_file())
        copied = self.project / 'adder_trans/xspcomm/__init__.py'
        copied.unlink()
        self.command(['ninja', 'comp', 'copy_xspcomm'], env=env)
        self.assertTrue(copied.is_file())
        self.assertEqual(calls.read_text(), first)
        transaction.touch()
        self.command(['ninja', 'comp'], env=env)
        self.assertEqual([json.loads(line)[0] for line in calls.read_text()[len(first):].splitlines()], ['vlogan', 'vcs'])
        (self.project / 'example.py').write_text('raise SystemExit(42)\n')
        self.command(['ninja', 'run'], env=env, success=False)


if __name__ == '__main__':
    unittest.main()
