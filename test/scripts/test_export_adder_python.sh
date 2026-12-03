#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/common.sh"

require_cmd cmake
require_cmd python3

PICKER_BIN="$(resolve_picker)"
ROOT_DIR="${ROOT_DIR:-$(git rev-parse --show-toplevel 2>/dev/null || pwd)}"
PYTHON_TEST_DIR="$(mktemp -d "${TMPDIR:-/tmp}/picker-export-python.XXXXXX")"
trap 'rm -rf -- "${PYTHON_TEST_DIR}"' EXIT
python3 -m venv --without-pip "${PYTHON_TEST_DIR}/venv"

blue "[export-python] Exporting Adder.v to Python project"
rm -rf "${ROOT_DIR}/picker_out/Adder"
"${PICKER_BIN}" export \
  "${ROOT_DIR}/example/Adder/Adder.v" \
  --autobuild false \
  --sdir "${ROOT_DIR}/template" \
  --sname Adder \
  --tdir  "${ROOT_DIR}/picker_out/Adder" \
  --lang python \
  --sim verilator

cp "${ROOT_DIR}/example/Adder/example.py" "${ROOT_DIR}/picker_out/Adder/python/"
cat >> "${ROOT_DIR}/picker_out/Adder/python/example.py" <<'PY'

    import os
    from pathlib import Path
    import sys

    record_file = os.environ.get("PICKER_TEST_PYTHON_RECORD")
    if record_file:
        Path(record_file).write_text(str(Path(sys.prefix).resolve()))
PY

blue "[export-python] Building generated project"
# Reproduce the base Python hint from setup-python and leave the shell's python3 on PATH.
Python3_ROOT_DIR="$(python3 -c 'import sys; print(sys.base_prefix)')" \
  VIRTUAL_ENV="${PYTHON_TEST_DIR}/venv" PICKER_TEST_PYTHON_RECORD="${PYTHON_TEST_DIR}/prefix" \
  make -C "${ROOT_DIR}/picker_out/Adder" EXAMPLE=ON -j"$(nproc)"
expected_prefix="$(cd "${PYTHON_TEST_DIR}/venv" && pwd -P)"
actual_prefix="$(cat "${PYTHON_TEST_DIR}/prefix" 2>/dev/null || true)"
if [[ "${actual_prefix}" != "${expected_prefix}" ]]; then
  red "[export-python] Expected Python prefix ${expected_prefix}, got ${actual_prefix:-<no record from example>}"
  exit 1
fi

blue "[export-python] Verifying generated signals against xcomm ABI 6"
(
  cd "${ROOT_DIR}/picker_out"
  python3 - <<'PY'
import Adder as generated

assert generated.xsp.abi_version() == 6
assert generated.xsp.XTriggerEngine.CoverageVersion() == 5
assert generated.xsp.XTriggerEngine.CombinationalVersion() == 1
dut = generated.DUTAdder()
try:
    for name in ("a", "b", "cin", "sum", "cout"):
        signal = getattr(dut, name)
        assert isinstance(signal, generated.xsp.XData), name
        assert dut[name].CSelf() == signal.CSelf(), name
    try:
        dut.a = 0
    except AssertionError:
        pass
    else:
        raise AssertionError("assigning a signal must use its value property")

    mask = (1 << 128) - 1
    for a, b, cin in ((0, 0, 0), (mask, 1, 0), (1 << 127, 1 << 127, 1)):
        dut["a"].value, dut.b.value, dut.cin.value = a, b, cin
        dut.Step(1)
        expected = a + b + cin
        assert dut.sum.value == expected & mask
        assert dut.cout.value == expected >> 128
    clock = dut.GetXClock()
    # Pure combinational inputs are immediately committed, without InitClock.
    for signal in (dut.a, dut.b, dut.cin):
        signal.AsImmWrite()
    tick = clock.GetHalfTick()
    for a, b, cin in ((1, 2, 0), (mask, 1, 0), (0, 0, 1)):
        dut.a.Set(a)
        dut.b.Set(b)
        dut.cin.Set(cin)
        dut.RefreshComb()
        expected = a + b + cin
        assert dut.sum.value == expected & mask
        assert dut.cout.value == expected >> 128
        assert clock.GetHalfTick() == tick
    engine = generated.xsp.XTriggerEngine(clock)
    competing = generated.xsp.XTriggerEngine(clock)
    assert not clock.IsControlled()
    tick = clock.GetHalfTick()
    engine.AcquireClock()
    try:
        for operation in (lambda: dut.Step(1), lambda: clock.RawStep(1),
                          clock.StepHalf, dut.RefreshComb, clock.RefreshComb,
                          clock.RefreshCombT, clock.eval, clock.eval_t, competing.AcquireClock):
            try:
                operation()
            except RuntimeError:
                pass
            else:
                raise AssertionError("clock ownership was bypassed")
            assert clock.GetHalfTick() == tick

        # Engine-owned combination sampling is allowed while manual entry is blocked.
        dut.a.Set(5)
        dut.b.Set(6)
        dut.cin.Set(0)
        expected = 11
        sample = engine.ArmEdge(generated.xsp.XPhase_CombStable)
        result = engine.SamplePhase(generated.xsp.XPhase_CombStable)
        assert result.advanced_ticks == 0 and len(result.hits) == 1
        assert result.hits[0].kind == generated.xsp.XHitKind_CombStable
        assert dut.sum.value == expected and clock.GetHalfTick() == tick
        assert engine.Disarm(sample)

        cycles = engine.ArmClockCycles(2)
        result = engine.RunUntil(8)
        assert result.advanced_ticks == 4
        assert len(result.hits) == 1 and result.hits[0].tick == tick + 4
        assert engine.Disarm(cycles)

        point = generated.xsp.XCoveragePoint()
        point.signal = dut.cin
        bin_spec = generated.xsp.XCoverageBin()
        bin_spec.point_id = 0
        bin_spec.program.root = engine.ExprNewConst(1)
        points = generated.xsp.XCoveragePointVector([point])
        bins = generated.xsp.XCoverageBinVector([bin_spec])
        sample = engine.ArmSample(generated.xsp.XPhase_RisingStable)
        engine.AttachCoverage(sample, points, bins)
        result = engine.RunUntil(4)
        snapshot = engine.CoverageSnapshot(sample)
        assert result.advanced_ticks == 4 and not result.hits
        assert snapshot.counters[0] == snapshot.counters[-1] == 2
        assert engine.Disarm(sample)
    finally:
        engine.Clear()
        engine.ReleaseClock()
    assert not clock.IsControlled()
    dut.RefreshComb()
    dut.Step(1)
    assert dut.sum.value == expected & mask
    assert dut.cout.value == expected >> 128
finally:
    dut.Finish()
PY
)

python3 "${SCRIPT_DIR}/test_comb_refresh_contract.py" -v

green "[export-python] OK"
