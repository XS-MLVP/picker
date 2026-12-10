"""Verify the mem_direct generator follows the Verilator model's C++ contract."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
PICKER = Path(os.getenv('PICKER_BIN', ROOT / 'build/bin/picker')).resolve()


def render_build(source):
    header = source.parent / 'build/DPIProbe/VProbe___024root.h'
    shutil.copyfile(ROOT / 'test/data/VTop___024root.h', header)
    subprocess.run([PICKER, 'export', header, '--sname', 'Probe', '--sdir', ROOT / 'template/mem_direct',
                    '--tdir', source, '--rw', 'mem_direct', '--autobuild', 'false'], check=True, capture_output=True)


class MemDirectTimingTest(unittest.TestCase):
    def compile_flags(self, timing: bool, compiler=None) -> str:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / "mem_direct"
            header = root / "build/DPIProbe/VProbe___024root.h"
            header.parent.mkdir(parents=True)
            render_build(source)
            (source / "gen_addr.cpp").write_text("")
            (source / "gen_addr.hpp").write_text("")
            header.write_text(
                '#include "verilated_timing.h"\n' if timing else "// no timing\n"
            )
            subprocess.run([PICKER, 'inputs', 'probe', 'sim=verilator', 'top=Probe', f'header={header}',
                            'shards=1', '--', compiler or 'c++'], cwd=source, check=True)
            result = subprocess.run(['ninja', '-t', 'commands', 'gen_addr.o'], cwd=source, capture_output=True, text=True, check=True)
            return next(
                item for item in result.stdout.splitlines()
                if "gen_addr.cpp" in item and "-c" in item
            )

    def test_timing_model_uses_cxx20_coroutines(self):
        flags = self.compile_flags(timing=True, compiler=self.gcc_compiler())
        self.assertIn("-std=c++20", flags)
        self.assertIn("-fcoroutines", flags)
        self.assertNotIn("-std=c++17", flags)

    def test_clang_timing_model_uses_cxx20(self):
        flags = self.compile_flags(timing=True, compiler=self.clang_compiler())
        self.assertIn("-std=c++20", flags)
        self.assertNotIn("-fcoroutines", flags)

    def test_plain_model_keeps_cxx17(self):
        flags = self.compile_flags(timing=False)
        self.assertIn("-std=c++17", flags)
        self.assertNotIn("-fcoroutines", flags)
        self.assertNotIn("gen_addr_pch.hpp", flags)

    def gcc_compiler(self):
        compiler = shutil.which("g++")
        if not compiler or "gcc version " not in subprocess.run(
                [compiler, "-v"], capture_output=True, text=True, check=True).stderr:
            self.skipTest("GCC required for the mem_direct PCH")
        return compiler

    def clang_compiler(self):
        compiler = shutil.which("clang++")
        if not compiler:
            self.skipTest("Clang required for the Clang mem_direct PCH")
        return compiler

    def test_gcc_pch_auto_considers_work_and_parallelism(self):
        self.check_pch_auto(self.gcc_compiler(), gcc=True)

    def test_clang_pch_auto_requires_more_waves(self):
        self.check_pch_auto(self.clang_compiler(), gcc=False)

    def check_pch_auto(self, compiler, *, gcc):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / "mem_direct"
            model = root / "build/DPIProbe"
            model.mkdir(parents=True)
            render_build(source)
            (source / "gen_addr.hpp").write_text("")
            header = model / "VProbe___024root.h"
            header.write_text("")
            def uses_pch(count, jobs):
                subprocess.run([PICKER, 'inputs', 'probe', 'sim=verilator', 'top=Probe', f'header={header}',
                                f'shards={count-1}', f'jobs={jobs}', 'pch=auto', '--', compiler], cwd=source, check=True)
                return '-x c++-header' in (source / 'build.ninja').read_text()

            available = len(os.sched_getaffinity(0)) if hasattr(os, 'sched_getaffinity') else os.cpu_count()
            if available < 4:
                self.skipTest('PCH parallelism comparison requires four available CPUs')
            self.assertEqual(uses_pch(8, 4), gcc)
            if available >= 8:
                self.assertFalse(uses_pch(8, 8))
            self.assertFalse(uses_pch(1, 1))
            self.assertEqual(uses_pch(12, 4), gcc)
            self.assertTrue(uses_pch(16, 4))

            # Equal jobs and objects: the header-size threshold alone selects GCC's PCH.
            with header.open('wb') as file:
                file.write(b'#include "verilated_timing.h"\n')
                file.truncate(2 * 1024**3)
            self.assertEqual(uses_pch(4, 4), gcc)

    def test_gcc_pch_rebuilds_with_model_headers_and_flags(self):
        self.check_pch_rebuilds(self.gcc_compiler(), "gen_addr_pch.hpp.gch", "-include gen_addr_pch.hpp -fpch-deps")

    def test_clang_pch_rebuilds_with_model_headers_and_flags(self):
        self.check_pch_rebuilds(self.clang_compiler(), "gen_addr_pch.hpp.pch", "-include-pch gen_addr_pch.hpp.pch")

    def check_pch_rebuilds(self, compiler, pch_file, include_flags):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / "mem_direct"
            model = root / "build/DPIProbe"
            model.mkdir(parents=True)
            render_build(source)
            (source / "gen_addr.hpp").write_text('#pragma once\n#include "VProbe___024root.h"\n')
            (model / "VProbe___024root.h").write_text('#include "layout.hpp"\n')
            layout = model / "layout.hpp"
            layout.write_text("inline constexpr int model_value = 1;\n")
            (source / "gen_addr.cpp").write_text("int model_offset();\nint main() { return model_offset(); }\n")
            shard = source / "offsets_0.cpp"
            shard.write_text(
                '#include "gen_addr.hpp"\nint model_offset() { return model_value + OFFSET; }\n')
            model_object = model / "model.o"
            subprocess.run([compiler, "-x", "c++", "-c", "-", "-o", model_object],
                           input="int probe_model_archive = 1;\n", text=True, check=True)
            archive = model.parent / "libDPIProbe.a"
            subprocess.run(["ar", "rcs", archive, model_object], check=True)

            def build(offset, pch="1"):
                with (source / 'probe.ninja').open('a') as config:
                    config.write(f'\ncxx = {compiler}\npch = {pch}\njobs = 2\n'
                                 f'cxxflags = -DOFFSET={offset} -H -Werror=invalid-pch\n')
                result = subprocess.run(['ninja', '-v', '-j2'], cwd=source, capture_output=True, text=True)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                return result

            def check_output(expected):
                self.assertEqual(subprocess.run([source / "export.bin"]).returncode, expected)

            def check_uses_pch(result):
                self.assertIn(include_flags, result.stdout)
                self.assertTrue((source / pch_file).is_file())
                if pch_file.endswith(".gch"):
                    self.assertRegex(result.stdout, r"(?m)^! .*gen_addr_pch\.hpp\.gch$")

            check_uses_pch(build(3))
            check_output(4)
            self.assertNotIn(" -c ", build(3, pch="auto").stdout)
            shard.write_text(shard.read_text() + "\n")
            cached_build = build(3, pch="auto")
            self.assertNotIn("-x c++-header", cached_build.stdout)
            check_uses_pch(cached_build)
            layout.write_text("inline constexpr int model_value = 2;\n")
            check_uses_pch(build(3))
            check_output(5)
            check_uses_pch(build(6))
            check_output(8)
            disabled_build = build(6, pch="0")
            self.assertNotIn(include_flags, disabled_build.stdout)
            check_output(8)
            layout.write_text("inline constexpr int model_value = 3;\n")
            self.assertIn("-c offsets_0.cpp", build(6, pch="0").stdout)
            check_output(9)

            archive.touch()
            relink = build(6, pch="0")
            self.assertIn("-o export.bin", relink.stdout)
            self.assertNotIn(" -c ", relink.stdout)


if __name__ == "__main__":
    unittest.main()
