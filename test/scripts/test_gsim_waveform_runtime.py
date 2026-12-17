#!/usr/bin/env python3
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


FIRRTL = """FIRRTL version 3.3.0
circuit GsimTrace :
  module GsimTrace :
    input in : UInt<8>
    output out : UInt<8>

    connect out, in
"""

RUNTIME = """
from pathlib import Path
import sys
import UT_GsimTrace as generated
from UT_GsimTrace import DUTGsimTrace

tracing = sys.argv[1] == "fst"
assert generated.xsp.abi_version() == 6
dut = DUTGsimTrace()
try:
    assert dut.GetSimulator() == "gsim"
    assert dut.GetWaveFormat() == ("fst" if tracing else "")
    assert dut.WaveformPaused() == 0
    assert dut.PauseWaveformDump() == tracing
    assert dut.WaveformPaused() == int(tracing)
    assert dut.ResumeWaveformDump() == tracing
    assert dut.WaveformPaused() == 0

    if tracing:
        assert dut.PauseWaveformDump()
        dut.SetWaveform("runtime.fst")
        assert dut.WaveformPaused() == 0

    dut["in"].value = 3
    dut.Step()
    assert dut.out.value == 3
    assert dut.GetInternalSignal("out").value == 3

    assert dut.PauseWaveformDump() == tracing
    dut["in"].value = 5
    dut.Step()
    assert dut.out.value == 5
    assert dut.ResumeWaveformDump() == tracing
    dut["in"].value = 7
    dut.Step()
    assert dut.out.value == 7

    dut.dut.WaveformEnable(False)
    assert dut.WaveformPaused() == int(tracing)
    dut["in"].value = 9
    dut.Step()
    assert dut.out.value == 9
    dut.dut.WaveformEnable(True)
    assert dut.WaveformPaused() == 0
    dut["in"].value = 11
    dut.Step(2)
    assert dut.out.value == 11
    dut.FlushWaveform()

    if tracing:
        assert dut.PauseWaveformDump()
        dut.SetWaveform("rotated.fst")
        assert dut.WaveformPaused() == 0
        dut["in"].value = 13
        dut.Step()
        assert dut.out.value == 13
        dut.FlushWaveform()
finally:
    dut.Finish()
    dut.Finish()

if not tracing:
    assert not list(Path(".").glob("*.fst"))
"""


@unittest.skipUnless(shutil.which("gsim") and shutil.which("fst2vcd"), "gsim and fst2vcd are required")
class GsimWaveformRuntimeTest(unittest.TestCase):
    def run_command(self, arguments, *, cwd):
        result = subprocess.run(arguments, cwd=cwd, capture_output=True, text=True, timeout=600)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout

    def read_trace(self, path):
        text = self.run_command(["fst2vcd", str(path)], cwd=path.parent)
        handles = {}
        samples = {}
        timestamp = None
        for line in text.splitlines():
            fields = line.split()
            if len(fields) >= 6 and fields[0] == "$var":
                handles[fields[3]] = fields[4]
            elif line.startswith("#"):
                timestamp = int(line[1:])
            elif len(fields) == 2 and fields[0].startswith("b"):
                name = handles[fields[1]]
                samples.setdefault(name, {})[timestamp] = int(fields[0][1:], 2)
        return samples

    def test_waveform_api_with_and_without_tracing(self):
        root = Path(__file__).resolve().parents[2]
        picker = os.environ.get("PICKER_BIN", str(root / "build/bin/picker"))
        for trace in ("fst", "OFF"):
            with self.subTest(trace=trace), tempfile.TemporaryDirectory(prefix="picker-gsim-runtime.") as directory:
                base = Path(directory)
                source = base / "GsimTrace.fir"
                source.write_text(FIRRTL)
                output = base / "UT_GsimTrace"
                arguments = [picker, "export", str(source), "--sim", "gsim", "--lang", "python",
                             "--rw", "mem_direct", "--tdir", str(output), "--build-threads", "4"]
                if trace == "fst":
                    arguments += ["-w", "trace.fst"]
                self.run_command(arguments, cwd=base)
                self.run_command([sys.executable, "-c", RUNTIME, trace], cwd=base)
                if trace == "fst":
                    samples = self.read_trace(base / "runtime.fst")
                    self.assertEqual(samples["out"], {1: 3, 3: 7, 5: 11})
                    self.assertEqual(samples["gsim_cycle"], {1: 1, 3: 3, 5: 5, 6: 6})
                    self.assertEqual(self.read_trace(base / "rotated.fst")["out"], {7: 13})


if __name__ == "__main__":
    unittest.main()
