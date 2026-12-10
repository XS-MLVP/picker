#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/common.sh"

PICKER_BIN="$(resolve_picker)"
ROOT_DIR="${ROOT_DIR:-$(git rev-parse --show-toplevel 2>/dev/null || pwd)}"

blue "[pack-python] Generating UVM pack example for Python"
WORKDIR="${ROOT_DIR}/pack_example"
rm -rf "${WORKDIR}"
mkdir -p "${WORKDIR}"
cp "${ROOT_DIR}/example/Pack/adder_trans.sv" "${WORKDIR}/"

pushd "${WORKDIR}" >/dev/null
"${PICKER_BIN}" pack adder_trans.sv -e

blue "[pack-python] Building Python2UVM and UVM2Python examples"
for dir in 01_Py2UVM 02_UVM2Py; do
  cp -R uvmpy "${dir}"
  cp "${ROOT_DIR}/example/Pack/${dir}/example.py" "${dir}/"
  sed 's@../example/Pack/adder_trans.sv@../adder_trans.sv@g' \
    "${ROOT_DIR}/example/Pack/${dir}/example.sv" > "${dir}/example.sv"
  ninja -C "${dir}" -j"$(nproc)"
done
popd >/dev/null

green "[pack-python] OK"
