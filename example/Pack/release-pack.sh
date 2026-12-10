#!/usr/bin/env bash
set -eu

root=$(pwd)
pack_dir="${OUT_ROOT:-$root/output}/Pack"
example="$root/example/Pack"
picker="$root/build/bin/picker"

run_case() (
    name=$1
    mkdir -p "$pack_dir/$name"
    cd "$pack_dir/$name"
    case "$name" in
        adder) "$picker" pack --from-rtl "$root/example/Adder/Adder.v" -d -e -c
               cp "$root/example/Adder/example.py" uvmpy/
               cp "$root/example/Adder/example-uvm.sv" uvmpy/example.sv ;;
        multi) cp "$example/03_MultiTrans/"{alu_op.sv,alu_result.sv,filelist.txt} .
               "$picker" pack -f filelist.txt -n ALU -d -e -c
               cp "$example/03_MultiTrans/example.py" uvmpy/
               sed -e 's@"alu_op.sv"@"../alu_op.sv"@' -e 's@"alu_result.sv"@"../alu_result.sv"@' \
                   "$example/03_MultiTrans/example.sv" > uvmpy/example.sv ;;
        basic|dut|send|recv)
               cp "$example/adder_trans.sv" .
               args=()
               if [[ "$name" == dut ]]; then args+=(-d); fi
               "$picker" pack adder_trans.sv -e -c "${args[@]}"
               if [[ "$name" == send || "$name" == recv ]]; then
                   fixture=01_Py2UVM
                   if [[ "$name" == recv ]]; then fixture=02_UVM2Py; fi
                   cp "$example/$fixture/example.py" uvmpy/
                   sed 's@../example/Pack/adder_trans.sv@../adder_trans.sv@' "$example/$fixture/example.sv" > uvmpy/example.sv
               fi ;;
        *) exit 2 ;;
    esac
    ninja -C uvmpy run
)

if [[ ${1:-basic} == all ]]; then
    for name in basic dut multi recv send adder; do run_case "$name"; done
else
    run_case "${1:-basic}"
fi
