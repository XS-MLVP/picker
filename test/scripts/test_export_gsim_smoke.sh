#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/common.sh"

require_cmd cmake

PICKER_BIN="$(resolve_picker)"
TMP_DIR=$(mktemp -d "${TMPDIR:-/tmp}/picker-export-gsim.XXXXXX")
trap 'rm -rf "${TMP_DIR}"' EXIT
FIR="${TMP_DIR}/GsimTrace.fir"
OUTDIR="${TMP_DIR}/gsim-fst"

cat >"${FIR}" <<'EOF'
FIRRTL version 3.3.0
circuit GsimTrace :
  module GsimTrace :
    input in : UInt<8>
    output out : UInt<8>

    connect out, in
EOF

blue "[export-gsim-smoke] Exporting with --sim gsim (no build)"
"${PICKER_BIN}" export \
  "${FIR}" \
  --rw mem_direct \
  --autobuild false \
  --sim gsim \
  -w trace.fst \
  --tdir "${OUTDIR}"

test -d "${OUTDIR}"
test -f "${OUTDIR}/Makefile"
grep -Fq -- 'export TRACE := fst' "${OUTDIR}/Makefile"
grep -Fq -- '--trace-fst' "${OUTDIR}/cmake/gsim.cmake"
grep -Fq -- 'setWaveformPath("trace.fst")' "${OUTDIR}/dut_base.cpp"
grep -Fq -- 'this->top->dump(this->top->get_cycles());' "${OUTDIR}/dut_base.cpp"
grep -Fq -- 'find_package(Threads REQUIRED)' "${OUTDIR}/cmake/gsim.cmake"
grep -Fq -- 'find_package(ZLIB REQUIRED)' "${OUTDIR}/cmake/gsim.cmake"

blue "[export-gsim-smoke] Exporting without waveforms"
NO_WAVE_DIR="${TMP_DIR}/gsim-no-wave"
"${PICKER_BIN}" export \
  "${FIR}" \
  --rw mem_direct \
  --autobuild false \
  --sim gsim \
  --tdir "${NO_WAVE_DIR}"
grep -Fq -- 'export TRACE := OFF' "${NO_WAVE_DIR}/Makefile"
if grep -Fq -- 'setWaveformPath("")' "${NO_WAVE_DIR}/dut_base.cpp"; then
  red "[export-gsim-smoke] waveform setup leaked into a non-traced GSIM DUT"
  exit 1
fi

blue "[export-gsim-smoke] Rejecting unsupported GSIM VCD output"
if "${PICKER_BIN}" export \
  "${FIR}" \
  --rw mem_direct \
  --autobuild false \
  --sim gsim \
  -w trace.vcd \
  --tdir "${TMP_DIR}/gsim-vcd" >"${TMP_DIR}/gsim-vcd.log" 2>&1; then
  red "[export-gsim-smoke] GSIM unexpectedly accepted a VCD waveform"
  exit 1
fi
grep -Fq -- 'GSIM trace file must be .fst format' "${TMP_DIR}/gsim-vcd.log"

green "[export-gsim-smoke] OK"
