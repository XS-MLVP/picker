# Simulator and language support

## Simulators

`picker export --sim` accepts these values:

| Option | Environment | Notes |
| --- | --- | --- |
| `verilator` | Verilator and a C++ compiler | Default; used by the tutorials |
| `vcs` | VCS and its license; Verdi for FSDB | DPI/VPI, waveform, and code coverage integration |
| `gsim` | GSIM `master-2026-12-14-4ffac76` or newer | FIRRTL export, simulation stepping, native signal access, and FST waveforms |
| `uvs` | The UVS toolchain and license | Simulation stepping and USDB waveform integration |

Enable waveforms and checkpoints at export time:

| Feature | Export option | Support |
| --- | --- | --- |
| FST waveforms | `-w trace.fst` | Verilator; GSIM release `master-2026-12-14-4ffac76` or newer |
| VCD waveforms | `-w trace.vcd` | Verilator |
| FSDB waveforms | `-w trace.fsdb` | VCS + Verdi |
| USDB waveforms | `-w trace.usdb` | UVS |
| Code coverage | `--coverage` | Verilator and VCS; enabled metrics depend on build configuration |
| Checkpoints | `--checkpoints` | Verilator |
| Native memory access | `--rw mem_direct` | Verilator and GSIM |

`--rw mem_direct` builds an address generator against the generated model header,
using C++17 for ordinary models. With `--timing`, Picker detects the model header's
C++20 coroutine requirements. GCC also receives `-fcoroutines`. In a generated
project, CMake passes its configured C++ compiler, toolchain flags and Verilator's
model definitions and link dependencies to the address-generator Makefile.

GSIM exports use FIRRTL input with `--rw mem_direct` and support Python, C++, Java,
Scala, Go, and Lua bindings. FST files can be selected at export or changed at runtime.
GSIM's `FlushWaveform()` queues a flush for a later recorded step. Switch the
output path or call `Finish()` to finalize the current file.
VCD, DPI/VPI, code coverage, and checkpoints are not implemented by the GSIM
runtime. `RefreshComb()` does not currently evaluate combinational logic for GSIM.

Verilator address generators built with GCC or Clang use `MEM_DIRECT_PCH=auto` by default.
The build reuses a cached header. For a cold GCC build, it creates one if at
least three objects need compilation and the work spans multiple waves at the
available `make -j`/CPU parallelism or would repeat a large amount of root-header
parsing. With Clang, it waits until the work reaches a fourth wave. Pass
`MEM_DIRECT_PCH=0` to `make` to disable it, or `MEM_DIRECT_PCH=1` to force it.

### Unpacked arrays and Verilator versions

The **DPI and mem_direct** paths for fixed unpacked arrays are supported with
**Verilator 5.026 and newer**. The general build minimum for other features is
5.020.

| Array path | RTL regression coverage | Verified Verilator versions |
| --- | --- | --- |
| DPI ports | Python, C++, Java | 5.026, 5.052, 5.054 |
| mem_direct ports | Python, C++, Java | 5.026, 5.052, 5.054 |
| mem_direct internal arrays | Python, C++ | 5.026, 5.052, 5.054 |

Optional Go/Lua port-array RTL tests are enabled with `ARRAY_EXTRA_LANGUAGES=1`.
The Scala aggregate fixture verifies unpacked containers with Scala 2.13.16 and
Verilator 5.052.

Verilator 5.054 changed the generated text, so Picker has a dedicated 5.054
parser: the state section became `TRIVIALLY CONSTRUCTIBLE STATE`, storage types
are globally qualified (`::CData`, `::VlUnpacked<::QData, 1>`), a `TOP LEVEL PORTS`
union precedes the state, and decomposed arrays gain `__BRA__N__KET__` component
members. The storage layout itself is unchanged. The Adder mem_direct/FST path,
unpacked-array internal-signal access, and the Python aggregate regression were
verified with Verilator 5.054 and a 5.055 development build.

All six language generators use the shared array binding implementation.
Public arrays use xcomm's recursive `XArray` API, backed by shared internal bindings.
Use Picker and xcomm as a matched
toolchain, and regenerate and compile DUTs and single-file `.xscfg` configuration after upgrades.

Native element addresses and strides are computed by the C++ compiler against
the generated model. The access
code and layout metadata must be regenerated and compiled together when changing
Verilator or model build options.

Generated helper formats can change independently of the storage layout. Picker
selects the trace parser from the actual generated format, tolerates whitespace
in constant array selections. DPI prefers the declared C symbol. See
[array port access](../guides/export.md#export-unpacked-array-ports)
and [internal native arrays](../guides/internal-signals.md#access-a-native-array)
for the different indexing APIs.

### Struct and packed-array port views

Packed/unpacked structs and multidimensional packed arrays are exported with
the recursive xcomm containers described in [aggregate export](../guides/export.md#structs-and-multidimensional-packed-arrays).
Their minimum Verilator version is **5.048**. Ordinary unpacked arrays above retain their
5.026 minimum.
Packed objects bind one complete `XData`; unpacked objects bind independent
fields or elements. All layouts are derived from RTL, and native member
addresses/strides come from the generated C++ model.

| Paths | RTL regression languages | Verified Verilator versions |
| --- | --- | --- |
| DPI and mem_direct | Python, C++, Java | 5.052, 5.054 |
| DPI and mem_direct | Go, Lua | 5.052, 5.054 |
| VPI packed aggregates and unpacked arrays | Python, C++, Java, Go, Lua | 5.052, 5.054 |
| VPI recursive unpacked structs | Python, C++, Java, Go, Lua | 5.052, 5.054 |
| DPI, mem_direct, VPI aggregate fixture | Scala 2.13.16 | 5.052, 5.054 |

5.048 remains the functional minimum for aggregate views (the generated CMake
enforces it), but the CI regression anchors are now 5.052 and 5.054. 5.052
covers the 5.050 `alignas` handling and unpacked-struct VPI views.

The tests include nested structs, arrays of structs, mixed-direction bounds,
65-bit fields and original whole packed values. Python additionally covers
packed arrays of structs, multidimensional packed/unpacked composition,
multiple instances, enums and integer fields. VPI views use VPI handles and
Picker's RTL type layout. Unpacked-struct VPI views require Verilator 5.052 or
newer. The VPI aggregate-port fixture was verified in all six language bindings.
VPI registers packed type layouts from ports.

Use the matching xcomm SDK with native ABI 6 and rebuild generated DUTs.
DPI setters and mem_direct writes access the selected independent field or
array element directly.

## Languages

| `--lang` | Runtime or compiler |
| --- | --- |
| `python` | Python and matching development headers |
| `cpp` | A C++20 compiler |
| `java` | JDK |
| `scala` | JDK and Scala |
| `golang` | Go and a C++ compiler |
| `lua` | Lua and development headers |

Export requires installed binding resources for the selected language. See the [language guide](../guides/languages.md) for checks and example commands.

## Platforms and distribution

Linux is the primary build environment, and macOS supports Verilator and source builds. Select a Picker wheel for the operating system and architecture. The accompanying `uc-xcomm` wheel also matches the Python minor version; for example, `cp312` means CPython 3.12.

Use generated models with the toolchain and runtime libraries used during export. Regenerate and recompile after replacing those dependencies. Before distributing a model, run the short test from the [adder tutorial](../tutorials/first-dut.md) in the target environment to check imports, wide signals, and simulation stepping.
