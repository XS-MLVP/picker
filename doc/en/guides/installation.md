# Install Picker

The Python + Verilator examples require Picker, Verilator, SWIG, a C++ compiler, and Python development files. The steps below build from source. If you already have the compilation tools, you can also use a release package described at the end of this page.

## Prepare the tools

| Tool | Requirement or purpose |
| --- | --- |
| C++ compiler | C++20 support, such as GCC 11 or newer |
| CMake, GNU Make, Git | Build Picker itself and fetch its dependencies |
| Ninja 1.10+ | Build exported projects through their Make entry point |
| Python and development headers | Build Python extensions; use the same Python environment for compilation and execution |
| SWIG | 4.2 or newer, for language bindings |
| Verilator | 5.020 or newer, to compile RTL |
| bison, flex, gperf | Build supporting tools |
| zlib and lz4 development packages | Compression dependencies |

Follow the [Verilator installation guide](https://verilator.org/guide/latest/install.html) and the [SWIG download page](https://www.swig.org/download.html) to install these tools. Then check:

```sh
c++ --version
cmake --version
ninja --version
python3 --version
swig -version
verilator --version
```

On macOS, install the tools with Homebrew:

```sh
brew install cmake ninja pkgconf python3 swig verilator zlib lz4
```

## Build and install

Fetch the source and dependencies, then install into your user directory:

```sh
git clone https://github.com/XS-MLVP/picker.git
cd picker
make init
make install NPROC=4 BUILD_XSPCOMM_SWIG=python \
    ARGS="-DCMAKE_INSTALL_PREFIX=$HOME/.local/picker"
export PATH="$HOME/.local/picker/bin:$PATH"
```

`make init` downloads dependencies into `dependence/`. `NPROC=4` runs four compilation jobs; reduce it on machines with less memory. Add the `export PATH=...` line to your shell configuration to make Picker available in new terminals.

For use within the source directory, replace `make install` with `make build` and run commands through `./build/bin/picker`.

## Check the installation

```sh
picker --version
picker --check
```

`--check` reports the status of templates and language resources. The tutorial needs successful checks for templates and Python. You can add other languages when you need them.

Next, export and run the [adder tutorial](../tutorials/first-dut.md) to check the full compilation and simulation process.

## Install with pip

Install `uc-picker` in a Python 3.11+ environment:

```sh
python -m pip install uc-picker
python -m pip check
picker --version
```

Pip installs `uc-xcomm`, SWIG and Ninja automatically. Release wheels cover CPython
3.11–3.14 on Linux x86-64 (GLIBC 2.17 or newer) and ARM64 (`aarch64`, GLIBC 2.28
or newer).
GNU Make, the C++ compiler and the simulator remain system dependencies.
For other environments, use a matching native archive or build from source.

Ubuntu 26.04 LTS defaults to Python 3.14. When migrating, install `python3-venv`
and `python3-dev`, create a fresh venv with the target interpreter, reinstall
dependencies, and regenerate and rebuild existing Python DUTs. A separate
Python 3.13 installation needs its own venv and matching development headers.

## Use a release package

[GitHub Releases](https://github.com/XS-MLVP/picker/releases) provides Linux AppImages, installation archives, and Python wheels. Choose a file for the operating system and machine architecture. Picker wheels use `py3-none`; the accompanying `uc-xcomm` wheel also matches the Python minor version.

For an AppImage, make the downloaded file executable and run it. For an installation archive, extract the full directory and add its `bin` directory to `PATH`. Templates and runtime resources are located through the installation tree, so keep them together when distributing it.

To install wheels, put Picker and the dependency wheels listed in the release notes into `wheels/`, then run:

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install --no-index --find-links=wheels uc-picker
python -m pip check
picker --check
```

For offline installation, include wheels for `uc-xcomm>=2.0,<3`, `swig>=4.2.1,<5` and `ninja>=1.10` in `wheels/`. Building a new model also requires GNU Make, a simulator and a C++ compiler.

## Build wheels locally

From a source directory where you have run `make init`:

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install build
make wheel PYTHON="$VIRTUAL_ENV/bin/python"
python -m pip install --find-links=dist uc-picker
python -m pip check
```

The wheels are written to `dist/`. Picker wheels can be reused across supported Python minor versions on the same platform. The accompanying `uc-xcomm` wheel must match the target interpreter. Pip obtains SWIG and Ninja separately when installing from `dist/`.
