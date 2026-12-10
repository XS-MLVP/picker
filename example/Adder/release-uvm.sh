#!/bin/bash

OUT_ROOT="${OUT_ROOT:-output}"
OUT_DIR="${OUT_ROOT}/Adder"

rm -rf "$OUT_DIR"

ROOT=$(pwd)
mkdir -p "$OUT_ROOT"
(cd "$OUT_ROOT" && "$ROOT/build/bin/picker" pack --from-rtl "$ROOT/example/Adder/Adder.v" -n Adder -d -e) || exit 1
mv "$OUT_ROOT/uvmpy" "$OUT_DIR"
cp example/Adder/example.py "$OUT_DIR/"
cp example/Adder/example-uvm.sv "$OUT_DIR/example.sv"
ninja -C "$OUT_DIR"
