#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/common.sh"

require_cmd cmake
require_cmd ctest
require_cmd grep
require_cmd make
require_cmd verilator

PICKER_BIN="$(resolve_picker)"
ROOT_DIR="${ROOT_DIR:-$(git rev-parse --show-toplevel 2>/dev/null || pwd)}"

blue "[export-adder-memdirect-threads] Running parser regression"
cmake --build "${ROOT_DIR}/build" --target test_parser_verilator_root_unit --parallel "$(nproc 2>/dev/null || echo 2)"
ctest --test-dir "${ROOT_DIR}/build" --output-on-failure -R '^test_parser_verilator_root_unit$'

VERILATOR_VERSION_OUTPUT="$(verilator --version)"
read -r _ VERILATOR_VERSION _ <<<"${VERILATOR_VERSION_OUTPUT}"
VERILATOR_MAJOR="${VERILATOR_VERSION%%.*}"
VERILATOR_MINOR="${VERILATOR_VERSION#*.}"

if ((VERILATOR_MAJOR < 5 || (VERILATOR_MAJOR == 5 && 10#${VERILATOR_MINOR} < 50))); then
  green "[export-adder-memdirect-threads] SKIP: requires Verilator 5.050+"
  exit 0
fi

TEST_TMP_ROOT="$(mktemp -d)"
OUTDIR="${TEST_TMP_ROOT}/export"
trap 'rm -rf "${TEST_TMP_ROOT}"' EXIT
VFLAGS='--timing;--threads;2'
CLI_CFLAG='-DPICKER_MEM_DIRECT_CLI_FLAG=1'
CMAKE_CFLAG='-DPICKER_MEM_DIRECT_CMAKE_FLAG=1'
LINK_FLAG="-L${TEST_TMP_ROOT}"

if [[ "$(uname -s)" == Linux ]]; then
  require_cmd readelf
  cc -shared -fPIC -o "${TEST_TMP_ROOT}/libpicker_provider.so" -x c - <<'C'
int picker_provider(void) { return 0; }
C
  cc -shared -fPIC -o "${TEST_TMP_ROOT}/libpicker_consumer.so" -x c - <<'C'
int picker_provider(void);
int picker_consumer(void) { return picker_provider(); }
C
  VFLAGS+=";-LDFLAGS;-Wl,--push-state,--no-as-needed;-LDFLAGS;${TEST_TMP_ROOT}/libpicker_consumer.so;-LDFLAGS;-Wl,--pop-state"
  CLI_CFLAG+=" ${LINK_FLAG} -Wl,--as-needed,-rpath,${TEST_TMP_ROOT} -lpicker_provider"
fi

blue "[export-adder-memdirect-threads] Using ${VERILATOR_VERSION_OUTPUT}"
"${PICKER_BIN}" export \
  "${ROOT_DIR}/example/Adder/Adder.v" \
  --autobuild false \
  --sname Adder \
  --tname Adder \
  --rw mem_direct \
  --lang cpp \
  --tdir "${OUTDIR}" \
  -w "${OUTDIR}/trace.fst" \
  -V "${VFLAGS}" \
  --cflag "${CLI_CFLAG}"

ROOT_HEADER="${OUTDIR}/build/DPIAdder/VAdder___024root.h"
CONFIG_DB="${OUTDIR}/Adder.xscfg"
JOBS="$(nproc 2>/dev/null || echo 2)"

blue "[export-adder-memdirect-threads] Configuring the model before building the address generator"
SIMULATOR_FLAGS="${VFLAGS}" CFLAGS="${CLI_CFLAG}" COVERAGE=OFF CHECKPOINTS=OFF VPI=OFF \
  cmake -S "${OUTDIR}" -B "${OUTDIR}/build" -DSIMULATOR=verilator -DPROJECT=Adder -DTRACE=fst \
    -DRW_TYPE=MEM_DIRECT -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
    -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS_DEBUG=-Og \
    "-DCMAKE_CXX_FLAGS=${CMAKE_CFLAG}" "-DCMAKE_EXE_LINKER_FLAGS=${LINK_FLAG}"
test -f "${ROOT_HEADER}"
test ! -e "${OUTDIR}/mem_direct"
python3 - "${OUTDIR}/build/compile_commands.json" <<'PY'
import json
import pathlib
import re
import sys

commands = json.loads(pathlib.Path(sys.argv[1]).read_text())
fast = next(command["command"] for command in commands
            if pathlib.Path(command["file"]).name == "VAdder.cpp")
slow = next(command["command"] for command in commands
            if pathlib.Path(command["file"]).name.endswith("__Slow.cpp"))
dut = next(command["command"] for command in commands
           if pathlib.Path(command["file"]).name == "dut_base.cpp")
optimization = re.compile(r"(?<!\S)-O(?:[0-3gs])(?!\S)")
assert optimization.findall(fast)[-1] == "-O3", fast
assert optimization.findall(slow)[-1] == "-O0", slow
assert optimization.findall(dut)[-1] == "-Og", dut
PY

blue "[export-adder-memdirect-threads] Retrying a failed address-generator link"
if make -C "${OUTDIR}" compile NPROC="${JOBS}" LDLIBS=-lpicker_mem_direct_missing_library > "${TEST_TMP_ROOT}/first.log" 2>&1; then
  echo 'Expected the address-generator link to fail with a missing library' >&2
  exit 1
fi
test -f "${OUTDIR}/mem_direct/gen_addr.o" || { tail -80 "${TEST_TMP_ROOT}/first.log"; exit 1; }
test ! -f "${OUTDIR}/mem_direct/export.bin"
grep -Fq 'picker_mem_direct_missing_library' "${TEST_TMP_ROOT}/first.log"
make -C "${OUTDIR}" compile NPROC="${JOBS}" | tee "${TEST_TMP_ROOT}/retry.log"
if grep -Eq 'mem_direct export START| -c gen_addr' "${TEST_TMP_ROOT}/retry.log"; then
  echo 'Retry should reuse the generated sources and compiled objects' >&2
  exit 1
fi
grep -Fq -- "${CMAKE_CFLAG}" "${OUTDIR}/mem_direct/.compile_flags"
grep -Fq -- "${CLI_CFLAG}" "${OUTDIR}/mem_direct/.compile_flags"
grep -F -- '-o export.bin' "${TEST_TMP_ROOT}/retry.log" | grep -Fq -- "${LINK_FLAG}"

if [[ -f "${TEST_TMP_ROOT}/libpicker_provider.so" ]]; then
  for target in build/libUTAdder.so mem_direct/export.bin; do
    readelf -d "${OUTDIR}/${target}" | grep -F 'Shared library: [libpicker_provider.so]'
  done
fi

test -f "${CONFIG_DB}"
if grep -Eq 'alignas\(VL_CACHE_LINE_BYTES\).*Adder_top__DOT__cin' "${ROOT_HEADER}"; then
  blue "[export-adder-memdirect-threads] Verifying generated alignas declarations"
else
  blue "[export-adder-memdirect-threads] Verilator did not emit an aligned cin declaration"
fi
grep -Fq 'Adder_top__DOT__cin' "${ROOT_HEADER}"
"${PICKER_BIN}" config "${CONFIG_DB}" --section variables --name Adder_top.cin > /dev/null

blue "[export-adder-memdirect-threads] Verifying --timing model C++ flags"
python3 "${SCRIPT_DIR}/test_mem_direct_timing.py" -v

green "[export-adder-memdirect-threads] OK"
