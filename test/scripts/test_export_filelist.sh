#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/common.sh"

PICKER_BIN="$(resolve_picker)"
ROOT_DIR="${ROOT_DIR:-$(git rev-parse --show-toplevel 2>/dev/null || pwd)}"
TMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/picker-export-filelist.XXXXXX")"
trap 'rm -rf "${TMP_DIR}"' EXIT

mkdir -p "${TMP_DIR}/list" "${TMP_DIR}/rtl/inc"

cat > "${TMP_DIR}/rtl/inc/inner.svh" <<'EOF'
`define WIDTH_BASE 4
EOF

cat > "${TMP_DIR}/rtl/inc/outer.svh" <<'EOF'
`include "inner.svh"
`define WIDTH (`WIDTH_BASE + 4)
EOF

cat > "${TMP_DIR}/rtl/top.sv" <<'EOF'
`include "inc/outer.svh"
module FileListTop(
    input logic [`WIDTH-1:0] a,
    output logic [$clog2(16)-1:0] b
);
endmodule
EOF

cat > "${TMP_DIR}/list/design.f" <<'EOF'
../rtl/top.sv
EOF

OUT_DIR="${TMP_DIR}/out/FileListTop"

blue "[export-filelist] Exporting from a filelist with a minimal tool PATH"
env PATH="/usr/bin:/bin" "${PICKER_BIN}" export \
  --autobuild false \
  --build-threads 3 \
  --sdir "${ROOT_DIR}/template" \
  --sname FileListTop \
  --fs "${TMP_DIR}/list/design.f" \
  --tdir "${OUT_DIR}" \
  --lang python \
  --sim verilator

test -d "${OUT_DIR}"
test -f "${OUT_DIR}/build.ninja"
test -d "${OUT_DIR}/python"
# Check the job limit that reaches Ninja, regardless of where Make reads it.
env -u MAKEFLAGS -u GNUMAKEFLAGS -u MFLAGS -u NPROC \
  make --no-print-directory -C "${OUT_DIR}" -n NINJA=ninja release | grep -Fx 'ninja -j3 release'

SPACE_OUT_DIR="${TMP_DIR}/out/path with spaces"
blue "[export-filelist] Rejecting a Verilator output path containing spaces"
if "${PICKER_BIN}" export \
  --autobuild false \
  --sname FileListTop \
  --fs "${TMP_DIR}/list/design.f" \
  --tdir "${SPACE_OUT_DIR}" \
  --lang python \
  --sim verilator > "${TMP_DIR}/space-path.log" 2>&1; then
  echo 'Expected Verilator export to reject an output path containing spaces' >&2
  exit 1
fi
grep -Fq 'Verilator output path' "${TMP_DIR}/space-path.log"
test ! -e "${SPACE_OUT_DIR}"

SPACE_CWD="${TMP_DIR}/working dir"
mkdir -p "${SPACE_CWD}"
if (cd "${SPACE_CWD}" && "${PICKER_BIN}" export \
  --autobuild false \
  --sname FileListTop \
  --fs "${TMP_DIR}/list/design.f" \
  --tdir out \
  --lang python \
  --sim verilator) > "${TMP_DIR}/space-cwd.log" 2>&1; then
  echo 'Expected Verilator export to reject a working directory containing spaces' >&2
  exit 1
fi
grep -Fq 'Verilator output path' "${TMP_DIR}/space-cwd.log"
test ! -e "${SPACE_CWD}/out"

MOVED_PROJECT="${TMP_DIR}/project with spaces"
cp -R "${OUT_DIR}" "${MOVED_PROJECT}"
if ninja -C "${MOVED_PROJECT}" compile > "${TMP_DIR}/space-source.log" 2>&1; then
  echo 'Expected the generated build to reject a project directory containing spaces' >&2
  exit 1
fi
grep -Fq 'Verilator project and build paths must not contain whitespace' "${TMP_DIR}/space-source.log"

green "[export-filelist] OK"
