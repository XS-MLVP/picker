package main

import (
	"fmt"
    "runtime"
    ut "UT_{{__TOP_MODULE_NAME__}}"
)

func main() {
    // Keep simulator calls on the OS thread that initializes the DUT.
    runtime.LockOSThread()
    defer runtime.UnlockOSThread()
    dut := ut.NewUT_{{__TOP_MODULE_NAME__}}()
	dut.Step(100)
    dut.Finish()
    fmt.Println("Step {{__TOP_MODULE_NAME__}} 100 times.")
}
